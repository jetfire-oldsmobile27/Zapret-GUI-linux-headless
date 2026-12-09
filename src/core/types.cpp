#include "core/types.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace zapret {

namespace {

QJsonArray protocolsToJson(const QVector<Protocol>& protocols)
{
    QJsonArray array;
    for (const Protocol protocol : protocols) {
        array.append(protocolName(protocol).toString());
    }
    return array;
}

QJsonObject probeToJson(const ProbeResult& probe)
{
    return probe.toJson();
}

QJsonArray probesToJson(const QVector<ProbeResult>& probes)
{
    QJsonArray array;
    for (const ProbeResult& probe : probes) {
        array.append(probeToJson(probe));
    }
    return array;
}

}  // namespace

Protocol protocolFromName(const QString& value)
{
    return value.compare(QStringLiteral("quic"), Qt::CaseInsensitive) == 0 ? Protocol::Quic
                                                                          : Protocol::Https;
}

QString targetKey(const QString& url, const QString& validator)
{
    return url + QChar(0x1f) + validator;
}

QJsonObject Strategy::toJson() const
{
    QJsonObject object;
    object.insert(QStringLiteral("id"), id_);
    object.insert(QStringLiteral("name"), name_);
    object.insert(QStringLiteral("family"), family_);
    object.insert(QStringLiteral("protocol"), protocolName(protocol_).toString());
    object.insert(QStringLiteral("options"), QJsonArray::fromStringList(options_));
    object.insert(QStringLiteral("tier"), tier_);
    object.insert(QStringLiteral("risk"), risk_);
    object.insert(QStringLiteral("description"), description_);
    return object;
}

namespace {

QString expandToken(QString value, const StrategyPaths& paths)
{
    static const QString fake_stun_suffix = QStringLiteral("/stun.bin");
    static const QString fake_stun2_suffix = QStringLiteral("/stun2.bin");
    static const QString fake_sochi_suffix = QStringLiteral("/tls_clienthello_sochi_park.bin");
    static const QString fake_discord_suffix = QStringLiteral("/ACTIVE_DISCORD_UDP.bin");

    const QDir bin_dir = QFileInfo(paths.fake_tls_).absoluteDir();
    const QString bin_path = bin_dir.absolutePath();

    value.replace(QStringLiteral("{fake_tls}"), paths.fake_tls_);
    value.replace(QStringLiteral("{fake_tls_max}"),
                  paths.fake_tls_max_.isEmpty() ? paths.fake_tls_ : paths.fake_tls_max_);
    value.replace(QStringLiteral("{fake_tls_4pda}"),
                  paths.fake_tls_4pda_.isEmpty() ? paths.fake_tls_ : paths.fake_tls_4pda_);
    value.replace(QStringLiteral("{fake_quic}"), paths.fake_quic_);
    value.replace(QStringLiteral("{fake_stun}"), bin_path + fake_stun_suffix);
    value.replace(QStringLiteral("{fake_stun2}"), bin_path + fake_stun2_suffix);
    value.replace(QStringLiteral("{fake_tls_sochi}"), bin_path + fake_sochi_suffix);
    value.replace(QStringLiteral("{fake_discord_active}"), bin_path + fake_discord_suffix);
    return value;
}

}  // namespace

QStringList renderStrategyOptions(const Strategy& strategy, const StrategyPaths& paths)
{
    QStringList rendered;
    rendered.reserve(strategy.options_.size());
    for (const QString& option : strategy.options_) {
        rendered.append(expandToken(option, paths));
    }
    return rendered;
}

QJsonObject ProbeResult::toJson() const
{
    QJsonObject object;
    object.insert(QStringLiteral("url"), target_.url_);
    object.insert(QStringLiteral("hostname"), target_.hostname_);
    object.insert(QStringLiteral("service"), target_.service_);
    object.insert(QStringLiteral("profile"),
                  target_.profile_.isEmpty() ? target_.service_ : target_.profile_);
    object.insert(QStringLiteral("target_validator"), target_.validator_);
    object.insert(QStringLiteral("validator"), validator_);
    object.insert(QStringLiteral("success"), success_);
    if (http_code_.has_value()) {
        object.insert(QStringLiteral("http_code"), *http_code_);
    } else {
        object.insert(QStringLiteral("http_code"), QJsonValue::Null);
    }
    object.insert(QStringLiteral("elapsed"), std::round(elapsed_ * 1000.0) / 1000.0);
    object.insert(QStringLiteral("remote_ip"), remote_ip_);
    object.insert(QStringLiteral("error"), error_);
    return object;
}

int CandidateResult::successes() const
{
    return static_cast<int>(std::count_if(probes_.cbegin(), probes_.cend(),
                                          [](const ProbeResult& probe) { return probe.success_; }));
}

int CandidateResult::total() const
{
    return probes_.size();
}

double CandidateResult::passRate() const
{
    return total() > 0 ? static_cast<double>(successes()) / static_cast<double>(total()) : 0.0;
}

double CandidateResult::meanTime() const
{
    double sum = 0.0;
    int count = 0;
    for (const ProbeResult& probe : probes_) {
        if (probe.success_) {
            sum += probe.elapsed_;
            ++count;
        }
    }
    return count > 0 ? sum / static_cast<double>(count) : std::numeric_limits<double>::infinity();
}

bool CandidateResult::passed() const
{
    return startup_ok_ && probeMatrixPassed(probes_);
}

QJsonObject CandidateResult::toJson() const
{
    QJsonObject object;
    object.insert(QStringLiteral("strategy"), strategy_.toJson());
    object.insert(QStringLiteral("startup_ok"), startup_ok_);
    object.insert(QStringLiteral("error"), error_);
    object.insert(QStringLiteral("profile"), profile_);
    object.insert(QStringLiteral("pass_rate"), std::round(passRate() * 1000.0) / 1000.0);
    const double mean_time = meanTime();
    object.insert(QStringLiteral("mean_time"),
                  std::isfinite(mean_time) ? QJsonValue(std::round(mean_time * 1000.0) / 1000.0)
                                           : QJsonValue(QJsonValue::Null));
    object.insert(QStringLiteral("probes"), probesToJson(probes_));
    object.insert(QStringLiteral("confirmation"), probesToJson(confirmation_));
    return object;
}

bool probeMatrixPassed(const QVector<ProbeResult>& probes)
{
    if (probes.isEmpty()) {
        return false;
    }

    QHash<QString, QVector<ProbeResult>> by_target;
    for (const ProbeResult& probe : probes) {
        // The same URL can legitimately have two protocol-specific target
        // definitions. Keep validators separate so a generic HTTP probe cannot
        // satisfy (or poison) a protocol-specific one.
        const QString key = targetKey(probe.target_.url_, probe.target_.validator_);
        by_target[key].append(probe);
    }

    QHash<QString, QVector<bool>> alternatives;
    for (auto iterator = by_target.cbegin(); iterator != by_target.cend(); ++iterator) {
        const QVector<ProbeResult>& target_probes = iterator.value();
        const Target& target = target_probes.first().target_;
        const bool target_passed = std::all_of(target_probes.cbegin(), target_probes.cend(),
                                               [](const ProbeResult& probe) { return probe.success_; });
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

QJsonObject SearchOutcome::toJson() const
{
    QJsonObject object;
    object.insert(QStringLiteral("success"), success_);
    object.insert(QStringLiteral("message"), message_);
    object.insert(QStringLiteral("confidence"), confidence_);
    object.insert(QStringLiteral("output_profile"), output_profile_);
    object.insert(QStringLiteral("failed_profiles"),
                  QJsonArray::fromStringList(failed_profiles_));

    QJsonArray target_array;
    for (const Target& target : targets_) {
        QJsonObject item;
        item.insert(QStringLiteral("url"), target.url_);
        item.insert(QStringLiteral("hostname"), target.hostname_);
        item.insert(QStringLiteral("protocols"), protocolsToJson(target.protocols_));
        item.insert(QStringLiteral("service"), target.service_);
        item.insert(QStringLiteral("profile"),
                    target.profile_.isEmpty() ? target.service_ : target.profile_);
        item.insert(QStringLiteral("validator"), target.validator_);
        if (!target.resolve_ip_.isEmpty()) {
            item.insert(QStringLiteral("resolve_ip"), target.resolve_ip_);
        }
        target_array.append(item);
    }
    object.insert(QStringLiteral("targets"), target_array);
    object.insert(QStringLiteral("baseline"), probesToJson(baseline_));
    object.insert(QStringLiteral("validation"), probesToJson(validation_));

    object.insert(QStringLiteral("tcp_strategy"),
                  tcp_strategy_.has_value() ? QJsonValue(tcp_strategy_->toJson())
                                            : QJsonValue(QJsonValue::Null));
    object.insert(QStringLiteral("quic_strategy"),
                  quic_strategy_.has_value() ? QJsonValue(quic_strategy_->toJson())
                                             : QJsonValue(QJsonValue::Null));

    QJsonObject tcp_profiles;
    for (auto iterator = tcp_profiles_.cbegin(); iterator != tcp_profiles_.cend(); ++iterator) {
        tcp_profiles.insert(iterator.key(), iterator.value().toJson());
    }
    object.insert(QStringLiteral("tcp_profiles"), tcp_profiles);

    QJsonObject quic_profiles;
    for (auto iterator = quic_profiles_.cbegin(); iterator != quic_profiles_.cend(); ++iterator) {
        quic_profiles.insert(iterator.key(), iterator.value().toJson());
    }
    object.insert(QStringLiteral("quic_profiles"), quic_profiles);

    QJsonArray candidates;
    for (const CandidateResult& candidate : candidates_) {
        candidates.append(candidate.toJson());
    }
    object.insert(QStringLiteral("candidates"), candidates);
    return object;
}

}  // namespace zapret
