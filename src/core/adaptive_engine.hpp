#pragma once

#include "core/paths.hpp"
#include "core/profile.hpp"
#include "core/probe.hpp"
#include "core/types.hpp"

#include <QString>
#include <QVector>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class QTemporaryDir;

namespace zapret {

using ProgressCallback = std::function<void(double, const QString&)>;

struct AdaptiveOptions final {
    double timeout_seconds_{5.0};
    QVector<Target> targets_{};
    bool include_quic_{false};
    bool deep_search_{false};
    QString profile_name_{};
    bool save_report_{true};
};

class AdaptiveEngine final {
public:
    AdaptiveEngine(RuntimePaths paths,
                   AdaptiveOptions options,
                   ProgressCallback progress = {});
    ~AdaptiveEngine();

    AdaptiveEngine(const AdaptiveEngine&) = delete;
    AdaptiveEngine& operator=(const AdaptiveEngine&) = delete;

    [[nodiscard]] SearchOutcome run();
    void cancel();

private:
    [[nodiscard]] SearchOutcome runSearch();
    [[nodiscard]] std::optional<Strategy> searchProtocol(const QVector<Target>& targets,
                                                         Protocol protocol,
                                                         double progress_start,
                                                         double progress_end,
                                                         const QString& profile_name);
    [[nodiscard]] CandidateResult evaluate(const Strategy& strategy,
                                           const QVector<Target>& targets,
                                           const QString& profile_name);
    [[nodiscard]] std::pair<bool, QVector<ProbeResult>> validateSingle(
        const Strategy& strategy,
        const QVector<Target>& targets,
        const QString& profile_name);
    [[nodiscard]] std::pair<QVector<ProbeResult>, int> validateCombined(
        const QVector<Target>& targets,
        const QHash<QString, Strategy>& tcp_profiles,
        const QHash<QString, Strategy>& quic_profiles);
    [[nodiscard]] QVector<ProbeRequest> requestsFor(const QVector<Target>& targets,
                                                    Protocol protocol,
                                                    bool confirmation) const;
    [[nodiscard]] QVector<ProbeResult> probeStaged(const QVector<ProbeRequest>& requests,
                                                   bool retry_failures);
    [[nodiscard]] QVector<ProbeResult> retryFailed(const QVector<ProbeRequest>& requests,
                                                   const QVector<ProbeResult>& results,
                                                   double timeout_seconds,
                                                   int workers);

    [[nodiscard]] LaunchSpec strategySpec(const Strategy& strategy,
                                          const QString& profile_name) const;
    [[nodiscard]] LaunchSpec combinedSpec(const QHash<QString, Strategy>& tcp_profiles,
                                          const QHash<QString, Strategy>& quic_profiles) const;
    [[nodiscard]] QString hostlistFor(const QString& profile_name) const;
    [[nodiscard]] bool validationPassed(const QVector<ProbeResult>& results,
                                        const QVector<ProbeRequest>& requests) const;
    [[nodiscard]] bool probeIsRequired(const ProbeResult& probe) const;

    void prepareHostlists(const QHash<QString, QVector<Target>>& groups);
    void writeReport(const SearchOutcome& outcome) const;
    [[nodiscard]] QString saveGeneratedProfile(const SearchOutcome& outcome) const;
    [[nodiscard]] QStringList conflictingProcesses() const;

    void notify(double value, const QString& label) const;
    void checkCancelled() const;

    RuntimePaths paths_{};
    AdaptiveOptions options_{};
    ProgressCallback progress_{};
    std::atomic<bool> cancelled_{false};
    mutable QVector<CandidateResult> candidates_{};
    QHash<QString, QString> hostlists_{};
    std::unique_ptr<QTemporaryDir> temporary_dir_{};
    double current_timeout_{5.0};
};

}  // namespace zapret
