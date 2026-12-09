#pragma once

#include "core/paths.hpp"
#include "core/profile.hpp"

#include <QByteArray>
#include <QProcess>
#include <QString>

#include <functional>

class QCoreApplication;

namespace zapret {

class NfqwsRunner final {
public:
    explicit NfqwsRunner(RuntimePaths paths);
    ~NfqwsRunner();

    NfqwsRunner(const NfqwsRunner&) = delete;
    NfqwsRunner& operator=(const NfqwsRunner&) = delete;

    [[nodiscard]] bool start(const LaunchSpec& spec,
                             QString* error = nullptr,
                             int ready_timeout_ms = 20000);
    void stop();
    [[nodiscard]] bool running() const;
    [[nodiscard]] QString log() const;
    [[nodiscard]] QString lastCommandLine() const;

    [[nodiscard]] static bool privilegedLaunchAvailable();
    [[nodiscard]] QString requiredPrivilegeHint() const;

private:
    [[nodiscard]] bool waitUntilReady(int timeout_ms, QString* error);
    void appendError(const QString& message);

    RuntimePaths paths_{};
    QProcess helper_{};
    QByteArray stdout_buffer_{};
    QString log_text_{};
    QString command_line_{};
    QString log_path_{};
    bool started_{false};
};

// Hidden mode executed by the GUI process or by pkexec. It reads one framed
// JSON request from stdin, owns the nftables transaction and nfqws lifetime,
// prints READY, and tears everything down when stdin closes.
[[nodiscard]] int runInternalHelper(QCoreApplication& application);

}  // namespace zapret
