#pragma once

#include "core/adaptive_engine.hpp"

#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>

namespace zapret::ui {

class AdaptiveWorker final : public QObject {
    Q_OBJECT

public:
    AdaptiveWorker(RuntimePaths paths, AdaptiveOptions options, QObject* parent = nullptr);
    ~AdaptiveWorker() override;

public slots:
    void run();
    void cancel();

signals:
    void progress(double fraction, const QString& label);
    void finished(bool success,
                  const QString& message,
                  const QString& profile_path,
                  const QString& confidence,
                  const QStringList& failed_profiles,
                  const QStringList& failed_targets);

private:
    RuntimePaths paths_{};
    AdaptiveOptions options_{};
    std::atomic<AdaptiveEngine*> active_engine_{nullptr};
    std::atomic<bool> cancel_requested_{false};
};

}  // namespace zapret::ui
