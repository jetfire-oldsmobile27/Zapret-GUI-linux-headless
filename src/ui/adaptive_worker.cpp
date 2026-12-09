#include "ui/adaptive_worker.hpp"

namespace zapret::ui {

AdaptiveWorker::AdaptiveWorker(RuntimePaths paths, AdaptiveOptions options, QObject* parent)
    : QObject{parent}
    , paths_{std::move(paths)}
    , options_{std::move(options)}
{
}

AdaptiveWorker::~AdaptiveWorker() = default;

void AdaptiveWorker::run()
{
    if (cancel_requested_.load()) {
        emit finished(false, QStringLiteral("Поиск отменён."), {}, {}, {}, {});
        return;
    }
    AdaptiveEngine engine(paths_, options_, [this](double fraction, const QString& label) {
        emit progress(fraction, label);
    });
    active_engine_.store(&engine);
    if (cancel_requested_.load()) {
        engine.cancel();
    }
    const SearchOutcome outcome = engine.run();
    active_engine_.store(nullptr);
    QStringList failed_targets;
    for (const Target& target : outcome.targets_) {
        const QString profile = target.profile_.isEmpty() ? target.service_ : target.profile_;
        if (outcome.failed_profiles_.contains(profile)) {
            failed_targets.append(target.url_);
        }
    }
    emit finished(outcome.success_, outcome.message_, outcome.output_profile_,
                  outcome.confidence_, outcome.failed_profiles_, failed_targets);
}

void AdaptiveWorker::cancel()
{
    cancel_requested_.store(true);
    if (AdaptiveEngine* engine = active_engine_.load(); engine != nullptr) {
        engine->cancel();
    }
}

}  // namespace zapret::ui
