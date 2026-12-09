#include "core/adaptive_engine.hpp"

#include "core/hostlist.hpp"
#include "core/probe.hpp"
#include "core/process.hpp"
#include "core/runner.hpp"
#include "core/strategy_catalog.hpp"
#include "core/targets.hpp"

#include <QDateTime>
#include <QFileInfo>
#include <QSet>
#include <QPair>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QThread>

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace zapret {

namespace {

class SearchCancelled final : public std::exception {
public:
    [[nodiscard]] const char* what() const noexcept override { return "search cancelled"; }
};

constexpr int kCombinedValidationRounds = 3;
constexpr int kCombinedValidationRequiredRounds = 2;
constexpr double kCombinedValidationRoundDelaySeconds = 0.75;
constexpr double kValidationTimeoutFloorSeconds = 8.0;

int profileRank(const QString& profile)
{
    static const QStringList order{
        QStringLiteral("youtube"), QStringLiteral("discord_app"),
        QStringLiteral("discord_update"), QStringLiteral("telegram"),
        QStringLiteral("xbox"), QStringLiteral("custom"),
    };
    const int index = order.indexOf(profile);
    return index < 0 ? order.size() : index;
}

QString probeKey(const Target& target, const QString& validator)
{
    return targetKey(target.url_, target.validator_) + QChar(0x1f) + validator;
}

QString safeProfileName(QString value)
{
    if (value.trimmed().isEmpty()) {
        value = QStringLiteral("NewAdaptiveProfile_")
                + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
    }
    value = value.trimmed();
    if (value.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
        value.chop(5);
    }
    value.replace(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N} _.\\-()]")),
                  QStringLiteral("_"));
    value.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    if (value.size() > 64) {
        value.truncate(64);
    }
    return value;
}

bool targetHasProtocol(const Target& target, Protocol protocol)
{
    return std::any_of(target.protocols_.cbegin(), target.protocols_.cend(),
                       [protocol](Protocol value) { return value == protocol; });
}

QVector<Target> collapseAlternatives(const QVector<QPair<Target, bool>>& classified)
{
    QSet<QString> reachable_alternatives;
    for (const auto& [target, blocked] : classified) {
        if (!target.alternative_group_.isEmpty() && !blocked) {
            reachable_alternatives.insert(target.alternative_group_);
        }
    }
    QVector<Target> blocked_targets;
    for (const auto& [target, blocked] : classified) {
        if (blocked && !reachable_alternatives.contains(target.alternative_group_)) {
            blocked_targets.append(target);
        }
    }
    return blocked_targets;
}

}  // namespace

AdaptiveEngine::AdaptiveEngine(RuntimePaths paths,
                               AdaptiveOptions options,
                               ProgressCallback progress)
    : paths_{std::move(paths)}
    , options_{std::move(options)}
    , progress_{std::move(progress)}
    , current_timeout_{options_.timeout_seconds_ < 1.0 ? 1.0 : options_.timeout_seconds_}
{
}

AdaptiveEngine::~AdaptiveEngine() = default;

void AdaptiveEngine::cancel()
{
    cancelled_.store(true);
}

SearchOutcome AdaptiveEngine::run()
{
    candidates_.clear();
    hostlists_.clear();
    cancelled_.store(false);
    try {
        SearchOutcome outcome = runSearch();
        if (options_.save_report_) {
            writeReport(outcome);
        }
        return outcome;
    } catch (const SearchCancelled&) {
        SearchOutcome outcome;
        outcome.success_ = false;
        outcome.targets_ = options_.targets_;
        outcome.candidates_ = candidates_;
        outcome.message_ = QStringLiteral("Поиск отменён.");
        if (options_.save_report_) {
            writeReport(outcome);
        }
        return outcome;
    }
}

SearchOutcome AdaptiveEngine::runSearch()
{
    SearchOutcome outcome;
    outcome.targets_ = options_.targets_;
    if (outcome.targets_.isEmpty()) {
        outcome.targets_ = targets::defaultTargets();
    }
    if (outcome.targets_.isEmpty()) {
        outcome.message_ = QStringLiteral("Не заданы цели для автоподбора.");
        return outcome;
    }

    if (!RuntimePaths::isRoot()) {
        // Every candidate needs an nfqws start/stop cycle. Asking Polkit for
        // each one is unusable and can leave half-applied firewall state, so
        // the whole search runs in one privileged process.
        outcome.message_ = QStringLiteral(
            "Адаптивный автоподбор требует root. Запустите: sudo zapret-gui --headless "
            "--autotune (или через systemd).");
        return outcome;
    }

    const QStringList missing = paths_.missingAdaptiveComponents();
    if (!missing.isEmpty()) {
        outcome.message_ = QStringLiteral("Не найдены компоненты: ") + missing.join(QStringLiteral(", "));
        return outcome;
    }
    const QStringList missing_libraries = paths_.missingSharedLibraries();
    if (!missing_libraries.isEmpty()) {
        outcome.message_ = QStringLiteral("nfqws не может загрузить библиотеки: ")
                           + missing_libraries.join(QStringLiteral("; "));
        return outcome;
    }

    const QStringList conflicts = conflictingProcesses();
    if (!conflicts.isEmpty()) {
        outcome.message_ = QStringLiteral("Перед поиском остановите активные средства обхода: ")
                           + conflicts.join(QStringLiteral(", "));
        return outcome;
    }

    temporary_dir_ = std::make_unique<QTemporaryDir>(
        QDir::tempPath() + QStringLiteral("/zapret-gui-adaptive-XXXXXX"));
    if (!temporary_dir_->isValid()) {
        outcome.message_ = QStringLiteral("Не удалось создать временный каталог: ")
                           + temporary_dir_->errorString();
        return outcome;
    }
    // nfqws normally drops privileges to the owner of resources/core. The
    // root-owned QTemporaryDir is 0700 by default, so make the directory and
    // its hostlists traversable for the drop target.
    QFile::setPermissions(temporary_dir_->path(),
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner
                              | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                              | QFileDevice::ExeGroup | QFileDevice::ReadOther
                              | QFileDevice::ExeOther);

    notify(0.01, QStringLiteral("Подготовка списков"));
    const QHash<QString, QVector<Target>> groups = hostlist::groupedTargets(outcome.targets_);
    prepareHostlists(groups);

    notify(0.04, QStringLiteral("Базовая проверка без zapret"));
    ProbeRunner baseline_runner(current_timeout_);
    QVector<ProbeRequest> baseline_requests;
    for (const Target& target : outcome.targets_) {
        if (targetHasProtocol(target, Protocol::Https)) {
            if (target.validator_ == QStringLiteral("websocket")
                || target.validator_ == QStringLiteral("discord_update")) {
                baseline_requests.append(
                    ProbeRequest{.target_ = target,
                                 .protocol_ = Protocol::Https,
                                 .validator_ = target.validator_});
            } else {
                baseline_requests.append(ProbeRequest{.target_ = target,
                                                      .protocol_ = Protocol::Https,
                                                      .validator_ = QStringLiteral("curl")});
                baseline_requests.append(ProbeRequest{.target_ = target,
                                                      .protocol_ = Protocol::Https,
                                                      .validator_ = QStringLiteral("native")});
            }
        }
        if (targetHasProtocol(target, Protocol::Quic)) {
            baseline_requests.append(ProbeRequest{.target_ = target,
                                                  .protocol_ = Protocol::Quic,
                                                  .validator_ = QStringLiteral("http3")});
        }
    }
    outcome.baseline_ = retryFailed(baseline_requests,
                                    baseline_runner.probeMany(baseline_requests, 8),
                                    current_timeout_, 8);

    QHash<QString, ProbeResult> baseline_results;
    for (const ProbeResult& probe : outcome.baseline_) {
        baseline_results.insert(probeKey(probe.target_, probe.validator_), probe);
    }

    QHash<QString, QVector<Target>> blocked_tcp;
    QHash<QString, QVector<Target>> blocked_quic;
    for (auto iterator = groups.cbegin(); iterator != groups.cend(); ++iterator) {
        QVector<QPair<Target, bool>> https_classification;
        for (const Target& target : iterator.value()) {
            if (!targetHasProtocol(target, Protocol::Https)) {
                continue;
            }
            if (target.validator_ == QStringLiteral("websocket")
                || target.validator_ == QStringLiteral("discord_update")) {
                const ProbeResult result = baseline_results.value(
                    probeKey(target, target.validator_));
                https_classification.append({target, !result.success_});
                continue;
            }
            const ProbeResult curl = baseline_results.value(
                probeKey(target, QStringLiteral("curl")));
            const ProbeResult native = baseline_results.value(
                probeKey(target, QStringLiteral("native")));
            const bool curl_failed = !curl.success_;
            const bool native_failed = native.validator_.isEmpty() ? false
                                                                   : (!native.success_
                                                                      && probeIsRequired(native));
            https_classification.append({target, curl_failed || native_failed});
        }
        const QVector<Target> blocked = collapseAlternatives(https_classification);
        if (!blocked.isEmpty()) {
            blocked_tcp.insert(iterator.key(), blocked);
        }

        QVector<QPair<Target, bool>> quic_classification;
        for (const Target& target : iterator.value()) {
            if (!targetHasProtocol(target, Protocol::Quic)) {
                continue;
            }
            const ProbeResult result = baseline_results.value(
                probeKey(target, QStringLiteral("http3")));
            quic_classification.append({target, !result.success_});
        }
        const QVector<Target> blocked_q = collapseAlternatives(quic_classification);
        if (!blocked_q.isEmpty()) {
            blocked_quic.insert(iterator.key(), blocked_q);
        }
    }

    if (blocked_tcp.isEmpty() && blocked_quic.isEmpty()) {
        outcome.message_ = QStringLiteral(
            "Все выбранные цели уже доступны без zapret; вмешивающаяся стратегия не нужна.");
        outcome.confidence_ = QStringLiteral("baseline-reachable");
        return outcome;
    }

    QHash<QString, Strategy> tcp_profiles;
    QStringList failed_profiles;
    QVector<QPair<QString, QVector<Target>>> tcp_items;
    for (auto iterator = blocked_tcp.cbegin(); iterator != blocked_tcp.cend(); ++iterator) {
        tcp_items.append({iterator.key(), iterator.value()});
    }
    std::sort(tcp_items.begin(), tcp_items.end(),
              [](const auto& left, const auto& right) {
                  const int left_rank = profileRank(left.first);
                  const int right_rank = profileRank(right.first);
                  if (left_rank != right_rank) {
                      return left_rank < right_rank;
                  }
                  return left.first < right.first;
              });
    for (int index = 0; index < tcp_items.size(); ++index) {
        checkCancelled();
        const double start = 0.10 + 0.52 * index / std::max(1, static_cast<int>(tcp_items.size()));
        const double end = 0.10 + 0.52 * (index + 1) / std::max(1, static_cast<int>(tcp_items.size()));
        const QString profile_name = tcp_items.at(index).first;
        const auto strategy = searchProtocol(tcp_items.at(index).second, Protocol::Https, start,
                                             end, profile_name);
        if (!strategy.has_value()) {
            // A service can be unavailable or blocked so deeply that no
            // tested primitive works. Do not throw away strategies found for
            // the other groups: keep searching and validate what works.
            failed_profiles.append(profile_name);
            notify(end, QStringLiteral("%1: стратегия не найдена, пропускаю группу")
                            .arg(profile_name));
            continue;
        }
        tcp_profiles.insert(profile_name, *strategy);
    }

    QHash<QString, Strategy> quic_profiles;
    QVector<QPair<QString, QVector<Target>>> quic_items;
    for (auto iterator = blocked_quic.cbegin(); iterator != blocked_quic.cend(); ++iterator) {
        if (options_.include_quic_) {
            quic_items.append({iterator.key(), iterator.value()});
        }
    }
    std::sort(quic_items.begin(), quic_items.end(),
              [](const auto& left, const auto& right) {
                  const int left_rank = profileRank(left.first);
                  const int right_rank = profileRank(right.first);
                  if (left_rank != right_rank) {
                      return left_rank < right_rank;
                  }
                  return left.first < right.first;
              });
    for (int index = 0; index < quic_items.size(); ++index) {
        checkCancelled();
        const double start = 0.62 + 0.16 * index / std::max(1, static_cast<int>(quic_items.size()));
        const double end = 0.62 + 0.16 * (index + 1) / std::max(1, static_cast<int>(quic_items.size()));
        const auto strategy = searchProtocol(quic_items.at(index).second, Protocol::Quic, start,
                                             end, quic_items.at(index).first);
        if (!strategy.has_value()) {
            notify(end, QStringLiteral("%1: QUIC не подтверждён, используется TCP fallback")
                            .arg(quic_items.at(index).first));
            continue;
        }
        quic_profiles.insert(quic_items.at(index).first, *strategy);
    }

    if (tcp_profiles.isEmpty() && quic_profiles.isEmpty()) {
        outcome.failed_profiles_ = failed_profiles;
        outcome.candidates_ = candidates_;
        outcome.message_ = QStringLiteral("Ни для одной группы не найдена рабочая стратегия.");
        if (!failed_profiles.isEmpty()) {
            outcome.message_ += QStringLiteral(" Группы: ")
                                + failed_profiles.join(QStringLiteral(", "));
        }
        return outcome;
    }

    notify(0.80, QStringLiteral("Финальная проверка объединённого профиля"));
    auto [validation, completed_rounds] = validateCombined(outcome.targets_, tcp_profiles,
                                                           quic_profiles);
    outcome.validation_ = validation;
    outcome.candidates_ = candidates_;
    outcome.tcp_profiles_ = tcp_profiles;
    outcome.quic_profiles_ = quic_profiles;
    outcome.failed_profiles_ = failed_profiles;
    if (!tcp_profiles.isEmpty()) {
        outcome.tcp_strategy_ = tcp_profiles.cbegin().value();
    }
    if (!quic_profiles.isEmpty()) {
        outcome.quic_strategy_ = quic_profiles.cbegin().value();
    }

    if (completed_rounds < kCombinedValidationRequiredRounds) {
        outcome.message_ = QStringLiteral(
                               "Победитель не прошёл повторную проверку (%1/%2 раундов, нужно %3).")
                               .arg(completed_rounds)
                               .arg(kCombinedValidationRounds)
                               .arg(kCombinedValidationRequiredRounds);
        if (!failed_profiles.isEmpty()) {
            outcome.message_ += QStringLiteral(" Без стратегии: ")
                                + failed_profiles.join(QStringLiteral(", ")) + QLatin1Char('.');
        }
        return outcome;
    }

    notify(1.0, QStringLiteral("Стратегия подтверждена"));
    outcome.success_ = true;
    outcome.confidence_ = QStringLiteral("validated-%1-of-%2-rounds")
                              .arg(completed_rounds)
                              .arg(kCombinedValidationRounds);
    outcome.message_ = QStringLiteral("Стратегия прошла %1 из %2 независимых раундов проверки.")
                           .arg(completed_rounds)
                           .arg(kCombinedValidationRounds);
    if (!failed_profiles.isEmpty()) {
        outcome.message_ += QStringLiteral(" Без стратегии: ")
                            + failed_profiles.join(QStringLiteral(", ")) + QLatin1Char('.');
    }
    outcome.output_profile_ = saveGeneratedProfile(outcome);
    return outcome;
}

std::optional<Strategy> AdaptiveEngine::searchProtocol(const QVector<Target>& targets,
                                                       Protocol protocol,
                                                       double progress_start,
                                                       double progress_end,
                                                       const QString& profile_name)
{
    const QVector<Strategy> candidates = catalog::strategiesFor(protocol, profile_name);
    const auto try_strategy = [this, &targets, &profile_name](const Strategy& strategy) {
        CandidateResult result = evaluate(strategy, targets, profile_name);
        candidates_.append(result);
        if (!result.passed()) {
            return false;
        }
        const auto [confirmed, confirmation] = validateSingle(strategy, targets, profile_name);
        candidates_.last().confirmation_ = confirmation;
        return confirmed;
    };

    for (int index = 0; index < candidates.size(); ++index) {
        checkCancelled();
        const Strategy& strategy = candidates.at(index);
        const double fraction = progress_start
                                + (progress_end - progress_start)
                                      * (static_cast<double>(index)
                                         / static_cast<double>(std::max(1, static_cast<int>(candidates.size()))));
        notify(fraction, QStringLiteral("%1: %2").arg(profile_name, strategy.name_));
        if (try_strategy(strategy)) {
            return strategy;
        }
    }

    if (!options_.deep_search_) {
        return std::nullopt;
    }

    // Second pass: local variations around the fastest families. This is the
    // fallback for addresses where the normal catalog has no working entry.
    QVector<Strategy> deep_candidates;
    QSet<QString> known_ids;
    for (const Strategy& strategy : candidates) {
        known_ids.insert(strategy.id_);
    }
    const int base_limit = std::min(16, static_cast<int>(candidates.size()));
    for (int index = 0; index < base_limit && deep_candidates.size() < 24; ++index) {
        for (const Strategy& refinement : catalog::refinementsFor(candidates.at(index))) {
            if (deep_candidates.size() >= 24) {
                break;
            }
            if (known_ids.contains(refinement.id_)) {
                continue;
            }
            known_ids.insert(refinement.id_);
            deep_candidates.append(refinement);
        }
    }
    notify(progress_end, QStringLiteral("%1: глубокий поиск, вариантов: %2")
                             .arg(profile_name)
                             .arg(deep_candidates.size()));
    for (int index = 0; index < deep_candidates.size(); ++index) {
        checkCancelled();
        const Strategy& strategy = deep_candidates.at(index);
        const double fraction = progress_start
                                + (progress_end - progress_start)
                                      * (0.5 + 0.5 * static_cast<double>(index)
                                                     / std::max(1, static_cast<int>(deep_candidates.size())));
        notify(fraction, QStringLiteral("%1: глубокий поиск — %2").arg(profile_name, strategy.name_));
        if (try_strategy(strategy)) {
            return strategy;
        }
    }
    return std::nullopt;
}

CandidateResult AdaptiveEngine::evaluate(const Strategy& strategy,
                                         const QVector<Target>& targets,
                                         const QString& profile_name)
{
    CandidateResult result;
    result.strategy_ = strategy;
    result.profile_ = profile_name;

    const LaunchSpec spec = strategySpec(strategy, profile_name);
    NfqwsRunner runner(paths_);
    QString error;
    if (!runner.start(spec, &error)) {
        result.startup_ok_ = false;
        result.error_ = error;
        return result;
    }
    const QVector<ProbeRequest> requests = requestsFor(targets, strategy.protocol_, false);
    result.probes_ = probeStaged(requests, false);
    runner.stop();
    return result;
}

std::pair<bool, QVector<ProbeResult>> AdaptiveEngine::validateSingle(
    const Strategy& strategy,
    const QVector<Target>& targets,
    const QString& profile_name)
{
    const LaunchSpec spec = strategySpec(strategy, profile_name);
    NfqwsRunner runner(paths_);
    QString error;
    if (!runner.start(spec, &error)) {
        ProbeResult result;
        if (!targets.isEmpty()) {
            result.target_ = targets.first();
        }
        result.validator_ = QStringLiteral("startup");
        result.error_ = error;
        return {false, {result}};
    }
    const QVector<ProbeRequest> requests = requestsFor(targets, strategy.protocol_, true);
    ProbeRunner probes(current_timeout_);
    probes.setTimeout(std::max(current_timeout_, kValidationTimeoutFloorSeconds));
    const QVector<ProbeResult> results = probeStaged(requests, true);
    runner.stop();
    return {validationPassed(results, requests), results};
}

std::pair<QVector<ProbeResult>, int> AdaptiveEngine::validateCombined(
    const QVector<Target>& targets,
    const QHash<QString, Strategy>& tcp_profiles,
    const QHash<QString, Strategy>& quic_profiles)
{
    QVector<ProbeResult> all_results;
    int passed_rounds = 0;
    const LaunchSpec spec = combinedSpec(tcp_profiles, quic_profiles);
    if (spec.tcp_ports_.isEmpty() && spec.udp_ports_.isEmpty()) {
        return {all_results, 0};
    }

    for (int round = 0; round < kCombinedValidationRounds; ++round) {
        checkCancelled();
        notify(0.80 + 0.19 * (static_cast<double>(round) / kCombinedValidationRounds),
               QStringLiteral("Проверка %1/%2").arg(round + 1).arg(kCombinedValidationRounds));

        QVector<ProbeRequest> requests;
        for (const Target& target : targets) {
            const QString profile = target.profile_.isEmpty() ? target.service_ : target.profile_;
            if (!tcp_profiles.contains(profile) && !quic_profiles.contains(profile)) {
                continue;
            }
            if (targetHasProtocol(target, Protocol::Https)) {
                if (target.validator_ == QStringLiteral("websocket")
                    || target.validator_ == QStringLiteral("discord_update")) {
                    requests.append(ProbeRequest{.target_ = target,
                                                 .protocol_ = Protocol::Https,
                                                 .validator_ = target.validator_});
                } else {
                    requests.append(ProbeRequest{.target_ = target,
                                                 .protocol_ = Protocol::Https,
                                                 .validator_ = QStringLiteral("native")});
                    requests.append(ProbeRequest{.target_ = target,
                                                 .protocol_ = Protocol::Https,
                                                 .validator_ = QStringLiteral("curl")});
                }
            }
            if (targetHasProtocol(target, Protocol::Quic) && quic_profiles.contains(profile)) {
                requests.append(ProbeRequest{.target_ = target,
                                             .protocol_ = Protocol::Quic,
                                             .validator_ = QStringLiteral("http3")});
            }
        }

        NfqwsRunner runner(paths_);
        QString error;
        if (!runner.start(spec, &error)) {
            ProbeResult startup;
            if (!requests.isEmpty()) {
                startup.target_ = requests.first().target_;
            }
            startup.validator_ = QStringLiteral("startup");
            startup.error_ = error;
            all_results.append(startup);
        } else {
            ProbeRunner probes(current_timeout_);
            probes.setTimeout(std::max(current_timeout_, kValidationTimeoutFloorSeconds));
            const QVector<ProbeResult> round_results = probeStaged(requests, true);
            all_results.append(round_results);
            if (validationPassed(round_results, requests)) {
                ++passed_rounds;
            }
            runner.stop();
        }

        if (round + 1 < kCombinedValidationRounds) {
            QThread::msleep(static_cast<unsigned long>(kCombinedValidationRoundDelaySeconds * 1000));
        }
    }
    return {all_results, passed_rounds};
}

QVector<ProbeRequest> AdaptiveEngine::requestsFor(const QVector<Target>& targets,
                                                  Protocol protocol,
                                                  bool confirmation) const
{
    QVector<ProbeRequest> requests;
    for (const Target& target : targets) {
        if (!targetHasProtocol(target, protocol)) {
            continue;
        }
        if (protocol == Protocol::Quic) {
            requests.append(ProbeRequest{.target_ = target,
                                         .protocol_ = Protocol::Quic,
                                         .validator_ = QStringLiteral("http3")});
            continue;
        }
        if (target.validator_ == QStringLiteral("websocket")
            || target.validator_ == QStringLiteral("discord_update")) {
            requests.append(ProbeRequest{.target_ = target,
                                         .protocol_ = Protocol::Https,
                                         .validator_ = target.validator_});
        } else if (confirmation) {
            requests.append(ProbeRequest{.target_ = target,
                                         .protocol_ = Protocol::Https,
                                         .validator_ = QStringLiteral("native")});
            requests.append(ProbeRequest{.target_ = target,
                                         .protocol_ = Protocol::Https,
                                         .validator_ = QStringLiteral("curl")});
        } else {
            requests.append(ProbeRequest{.target_ = target,
                                         .protocol_ = Protocol::Https,
                                         .validator_ = QStringLiteral("curl")});
        }
    }
    return requests;
}

QVector<ProbeResult> AdaptiveEngine::probeStaged(const QVector<ProbeRequest>& requests,
                                                 bool retry_failures)
{
    if (requests.isEmpty()) {
        return {};
    }
    ProbeRunner probes(current_timeout_);
    QVector<ProbeResult> results = probes.probeMany(requests, 8);
    if (retry_failures) {
        results = retryFailed(requests, results,
                              std::max(current_timeout_, kValidationTimeoutFloorSeconds), 8);
    }
    return results;
}

QVector<ProbeResult> AdaptiveEngine::retryFailed(const QVector<ProbeRequest>& requests,
                                                 const QVector<ProbeResult>& results,
                                                 double timeout_seconds,
                                                 int workers)
{
    QHash<QString, ProbeResult> by_key;
    for (const ProbeResult& result : results) {
        by_key.insert(probeKey(result.target_, result.validator_), result);
    }
    QVector<ProbeRequest> retry_requests;
    for (const ProbeRequest& request : requests) {
        const ProbeResult result = by_key.value(probeKey(request.target_, request.validator_));
        if (!result.success_ && probeIsRequired(result)) {
            retry_requests.append(request);
        }
    }
    if (retry_requests.isEmpty()) {
        return results;
    }
    QThread::msleep(250);
    // Retry in parallel: a blocked baseline can otherwise spend one validation
    // timeout per failed helper (eight failed probes meant ~64 seconds before
    // the first useful progress update).
    ProbeRunner probes(timeout_seconds);
    const QVector<ProbeResult> retries = probes.probeMany(retry_requests, workers);
    for (const ProbeResult& retry : retries) {
        by_key.insert(probeKey(retry.target_, retry.validator_), retry);
    }
    QVector<ProbeResult> merged;
    merged.reserve(results.size());
    for (const ProbeResult& result : results) {
        merged.append(by_key.value(probeKey(result.target_, result.validator_), result));
    }
    return merged;
}

LaunchSpec AdaptiveEngine::strategySpec(const Strategy& strategy,
                                        const QString& profile_name) const
{
    LaunchSpec spec;
    spec.name_ = strategy.name_;
    const QString hostlist = hostlistFor(profile_name);
    StrategyPaths paths;
    paths.fake_tls_ = paths_.payload(QStringLiteral("tls_clienthello_www_google_com.bin"));
    paths.fake_quic_ = paths_.payload(QStringLiteral("quic_initial_www_google_com.bin"));
    paths.fake_tls_max_ = paths_.payload(QStringLiteral("tls_clienthello_max_ru.bin"));
    paths.fake_tls_4pda_ = paths_.payload(QStringLiteral("tls_clienthello_4pda_to.bin"));
    const QStringList options = renderStrategyOptions(strategy, paths);

    if (strategy.protocol_ == Protocol::Quic) {
        spec.udp_ports_ = {QStringLiteral("443")};
        spec.arguments_ << QStringLiteral("--filter-udp=443")
                        << QStringLiteral("--filter-l7=quic")
                        << QStringLiteral("--hostlist=") + hostlist;
    } else {
        spec.tcp_ports_ = {QStringLiteral("80"), QStringLiteral("443")};
        spec.arguments_ << QStringLiteral("--filter-tcp=443")
                        << QStringLiteral("--hostlist=") + hostlist;
    }
    spec.arguments_.append(options);
    return spec;
}

LaunchSpec AdaptiveEngine::combinedSpec(const QHash<QString, Strategy>& tcp_profiles,
                                        const QHash<QString, Strategy>& quic_profiles) const
{
    LaunchSpec spec;
    spec.name_ = QStringLiteral("adaptive-combined");
    StrategyPaths paths;
    paths.fake_tls_ = paths_.payload(QStringLiteral("tls_clienthello_www_google_com.bin"));
    paths.fake_quic_ = paths_.payload(QStringLiteral("quic_initial_www_google_com.bin"));
    paths.fake_tls_max_ = paths_.payload(QStringLiteral("tls_clienthello_max_ru.bin"));
    paths.fake_tls_4pda_ = paths_.payload(QStringLiteral("tls_clienthello_4pda_to.bin"));

    QVector<QStringList> blocks;
    for (auto iterator = quic_profiles.cbegin(); iterator != quic_profiles.cend(); ++iterator) {
        QStringList block{
            QStringLiteral("--filter-udp=443"),
            QStringLiteral("--filter-l7=quic"),
            QStringLiteral("--hostlist=") + hostlistFor(iterator.key()),
        };
        block.append(renderStrategyOptions(iterator.value(), paths));
        blocks.append(block);
    }

    if (!tcp_profiles.isEmpty()) {
        spec.tcp_ports_ = {QStringLiteral("80"), QStringLiteral("443")};
        QStringList union_hosts;
        for (auto iterator = hostlists_.cbegin(); iterator != hostlists_.cend(); ++iterator) {
            QFile file(iterator.value());
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                continue;
            }
            const QStringList lines = QString::fromUtf8(file.readAll())
                                          .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            union_hosts.append(lines);
        }
        union_hosts.removeDuplicates();
        union_hosts.sort();
        const QString union_path = temporary_dir_->filePath(QStringLiteral("hosts-all.txt"));
        QFile union_file(union_path);
        if (union_file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            union_file.write((union_hosts.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
        }
        blocks.append(QStringList{
            QStringLiteral("--filter-tcp=80"),
            QStringLiteral("--hostlist=") + union_path,
            QStringLiteral("--dpi-desync=multisplit"),
            QStringLiteral("--dpi-desync-split-pos=method+2,midsld"),
        });
        for (auto iterator = tcp_profiles.cbegin(); iterator != tcp_profiles.cend(); ++iterator) {
            QStringList block{
                QStringLiteral("--filter-tcp=443"),
                QStringLiteral("--hostlist=") + hostlistFor(iterator.key()),
            };
            block.append(renderStrategyOptions(iterator.value(), paths));
            blocks.append(block);
        }
    }

    if (!quic_profiles.isEmpty()) {
        spec.udp_ports_ = {QStringLiteral("443")};
    }
    for (int index = 0; index < blocks.size(); ++index) {
        if (index > 0) {
            spec.arguments_.append(QStringLiteral("--new"));
        }
        spec.arguments_.append(blocks.at(index));
    }
    return spec;
}

QString AdaptiveEngine::hostlistFor(const QString& profile_name) const
{
    return hostlists_.value(profile_name);
}

bool AdaptiveEngine::validationPassed(const QVector<ProbeResult>& results,
                                      const QVector<ProbeRequest>& requests) const
{
    if (results.isEmpty() || requests.isEmpty()) {
        return false;
    }

    QHash<QString, QVector<ProbeResult>> by_target;
    for (const ProbeResult& result : results) {
        if (!probeIsRequired(result)) {
            continue;
        }
        by_target[targetKey(result.target_.url_, result.target_.validator_)].append(result);
    }

    QHash<QString, Target> expected;
    for (const ProbeRequest& request : requests) {
        expected.insert(targetKey(request.target_.url_, request.target_.validator_),
                        request.target_);
    }

    QHash<QString, QVector<bool>> alternatives;
    for (auto iterator = expected.cbegin(); iterator != expected.cend(); ++iterator) {
        const Target& target = iterator.value();
        const QVector<ProbeResult> target_results = by_target.value(iterator.key());
        const bool special = target.validator_ == QStringLiteral("websocket")
                             || target.validator_ == QStringLiteral("discord_update")
                             || target.validator_ == QStringLiteral("discord_browser");
        bool target_passed = false;
        if (special) {
            target_passed = !target_results.isEmpty()
                            && std::all_of(target_results.cbegin(), target_results.cend(),
                                           [](const ProbeResult& probe) { return probe.success_; });
        } else {
            QSet<QString> requested_validators;
            QSet<QString> successful_validators;
            bool http3_required = false;
            bool http3_passed = true;
            for (const ProbeResult& result : target_results) {
                requested_validators.insert(result.validator_);
                if (result.validator_ == QStringLiteral("http3")) {
                    http3_required = true;
                    http3_passed = http3_passed && result.success_;
                } else if (result.success_) {
                    successful_validators.insert(result.validator_);
                }
            }
            const int required_count = std::max(1, std::min(2, static_cast<int>(requested_validators.size())));
            target_passed = successful_validators.size() >= required_count && http3_passed;
            if (http3_required && target.service_ == QStringLiteral("telegram")) {
                target_passed = (successful_validators.size() >= 1) && http3_passed;
            }
        }
        if (!target.alternative_group_.isEmpty()) {
            alternatives[target.alternative_group_].append(target_passed);
        } else if (!target_passed) {
            return false;
        }
    }
    for (auto iterator = alternatives.cbegin(); iterator != alternatives.cend(); ++iterator) {
        const QVector<bool>& values = iterator.value();
        if (!std::any_of(values.cbegin(), values.cend(), [](bool value) { return value; })) {
            return false;
        }
    }
    return true;
}

bool AdaptiveEngine::probeIsRequired(const ProbeResult& probe) const
{
    if (probe.validator_ != QStringLiteral("native")) {
        return true;
    }
    const QString error = probe.error_.toLower();
    for (const QString& marker : {QStringLiteral("no credentials"), QStringLiteral("not found"),
                                  QStringLiteral("no such file")}) {
        if (error.contains(marker)) {
            return false;
        }
    }
    return true;
}

void AdaptiveEngine::prepareHostlists(const QHash<QString, QVector<Target>>& groups)
{
    int index = 0;
    for (auto iterator = groups.cbegin(); iterator != groups.cend(); ++iterator) {
        const QString safe_name = QString(iterator.key())
                                      .replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")),
                                               QStringLiteral("_"));
        const QString path = temporary_dir_->filePath(
            QStringLiteral("%1-hosts-%2.txt").arg(index, 2, 10, QLatin1Char('0')).arg(safe_name));
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            throw std::runtime_error("cannot write hostlist");
        }
        const QStringList hosts = hostlist::profileHosts(iterator.key(), iterator.value());
        file.write((hosts.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
        file.close();
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::ReadGroup
                                        | QFileDevice::ReadOther);
        hostlists_.insert(iterator.key(), path);
        ++index;
    }
}

void AdaptiveEngine::writeReport(const SearchOutcome& outcome) const
{
    QString error;
    if (!paths_.ensureStateDirectories(&error)) {
        return;
    }
    QSaveFile file(paths_.reportFile());
    if (!file.open(QIODevice::WriteOnly)) {
        return;
    }
    file.write(QJsonDocument(outcome.toJson()).toJson(QJsonDocument::Indented));
    file.commit();
}

QString AdaptiveEngine::saveGeneratedProfile(const SearchOutcome& outcome) const
{
    if (!outcome.success_) {
        return {};
    }
    QString error;
    if (!paths_.ensureStateDirectories(&error)) {
        return {};
    }
    QString name = safeProfileName(options_.profile_name_);
    // A generated profile must not shadow a built-in profile id. Otherwise
    // `--profile general` could pick the adaptive file on one run and the
    // shipped profile on another.
    const QDir built_in_dir(paths_.profilesDir());
    const QStringList built_in_ids = built_in_dir.entryList(
        {QStringLiteral("*.sh"), QStringLiteral("*.bat")}, QDir::Files, QDir::Name);
    for (const QString& file : built_in_ids) {
        if (QFileInfo(file).completeBaseName().compare(name, Qt::CaseInsensitive) == 0) {
            name += QStringLiteral("-adaptive");
            break;
        }
    }
    QDir directory(paths_.adaptiveDir());
    QString path = directory.filePath(name + QStringLiteral(".json"));
    int suffix = 2;
    while (QFileInfo::exists(path)) {
        path = directory.filePath(QStringLiteral("%1-%2.json").arg(name).arg(suffix++));
    }

    LaunchSpec spec = combinedSpec(outcome.tcp_profiles_, outcome.quic_profiles_);

    // combinedSpec() points at temporary hostlist files. Copy them next to the
    // generated profile and rewrite the argv so the profile remains usable after
    // the search process (and its QTemporaryDir) is gone.
    const QString profile_stem = QFileInfo(path).completeBaseName();
    const QString data_dir = directory.filePath(profile_stem + QStringLiteral(".d"));
    if (!QDir().mkpath(data_dir)) {
        return {};
    }
    QFile::setPermissions(data_dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                        | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                                        | QFileDevice::ExeGroup | QFileDevice::ReadOther
                                        | QFileDevice::ExeOther);
    const QDir temporary_dir{temporary_dir_->path()};
    const QStringList temporary_files = temporary_dir.entryList(QDir::Files);
    for (const QString& file_name : temporary_files) {
        const QString destination = data_dir + QLatin1Char('/') + file_name;
        if (QFile::exists(destination)) {
            QFile::remove(destination);
        }
        if (!QFile::copy(temporary_dir.filePath(file_name), destination)) {
            return {};
        }
        QFile::setPermissions(destination, QFileDevice::ReadOwner | QFileDevice::ReadGroup
                                              | QFileDevice::ReadOther);
    }
    for (QString& argument : spec.arguments_) {
        argument.replace(temporary_dir_->path(), data_dir);
    }
    const QString union_destination = data_dir + QStringLiteral("/hosts-all.txt");
    if (QFile::exists(union_destination)) {
        QFile::setPermissions(union_destination, QFileDevice::ReadOwner
                                                     | QFileDevice::ReadGroup
                                                     | QFileDevice::ReadOther);
    }

    QJsonObject object;
    object.insert(QStringLiteral("id"), profile_stem);
    object.insert(QStringLiteral("name"), profile_stem);
    object.insert(QStringLiteral("tcp_ports"), QJsonArray::fromStringList(spec.tcp_ports_));
    object.insert(QStringLiteral("udp_ports"), QJsonArray::fromStringList(spec.udp_ports_));
    object.insert(QStringLiteral("arguments"), QJsonArray::fromStringList(spec.arguments_));
    object.insert(QStringLiteral("data_dir"), data_dir);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return {};
    }
    file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        return {};
    }
    return path;
}

QStringList AdaptiveEngine::conflictingProcesses() const
{
    QStringList found;
    for (const QString& name : {QStringLiteral("nfqws"), QStringLiteral("nfqws2")}) {
        const ProcessResult result = runProcess(QStringLiteral("pgrep"),
                                                {QStringLiteral("-x"), name}, {}, 3000);
        if (result.ok() && !result.stdout_.trimmed().isEmpty()) {
            found.append(name);
        }
    }
    return found;
}

void AdaptiveEngine::notify(double value, const QString& label) const
{
    if (progress_) {
        progress_(std::clamp(value, 0.0, 1.0), label);
    }
}

void AdaptiveEngine::checkCancelled() const
{
    if (cancelled_.load()) {
        throw SearchCancelled();
    }
}

}  // namespace zapret
