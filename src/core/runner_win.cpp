#include "core/runner.hpp"

#include "core/process.hpp"

#include <QCoreApplication>
#include <QFileInfo>
#include <QThread>

namespace zapret {

namespace {

QString joinedPorts(const QStringList& ports)
{
    return ports.join(QLatin1Char(','));
}

}  // namespace

NfqwsRunner::NfqwsRunner(RuntimePaths paths)
    : paths_{std::move(paths)}
{
}

NfqwsRunner::~NfqwsRunner()
{
    stop();
}

bool NfqwsRunner::privilegedLaunchAvailable()
{
    return RuntimePaths::isRoot();
}

QString NfqwsRunner::requiredPrivilegeHint() const
{
    if (RuntimePaths::isRoot()) {
        return QStringLiteral("Запущено с правами администратора.");
    }
    return QStringLiteral("Для WinDivert нужны права администратора. "
                          "Запустите Zapret GUI от имени администратора.");
}

bool NfqwsRunner::start(const LaunchSpec& spec, QString* error, int ready_timeout_ms)
{
    stop();
    log_text_.clear();
    log_path_ = paths_.stateDir() + QStringLiteral("/winws.log");
    const QString executable = paths_.nfqws();
    if (executable.isEmpty() || !QFileInfo(executable).isFile()) {
        const QString message = QStringLiteral("winws.exe не найден: ") + executable;
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    if (spec.tcp_ports_.isEmpty() && spec.udp_ports_.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("Профиль не содержит портов winws.");
        }
        return false;
    }

    QStringList arguments;
    if (!spec.tcp_ports_.isEmpty()) {
        arguments.append(QStringLiteral("--wf-tcp=") + joinedPorts(spec.tcp_ports_));
    }
    if (!spec.udp_ports_.isEmpty()) {
        arguments.append(QStringLiteral("--wf-udp=") + joinedPorts(spec.udp_ports_));
    }
    arguments.append(spec.arguments_);
    command_line_ = quoteForLog(QStringList{executable} + arguments);

    helper_.setProgram(executable);
    helper_.setArguments(arguments);
    helper_.setWorkingDirectory(paths_.binDir());
    helper_.setProcessChannelMode(QProcess::MergedChannels);
    helper_.start();
    if (!helper_.waitForStarted(10000)) {
        const QString message = QStringLiteral("Не удалось запустить winws: ")
                                + helper_.errorString();
        log_text_.append(message);
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }

    // WinDivert loads asynchronously. waitForFinished() also detects an
    // immediate exit, which QProcess state alone does not guarantee.
    if (helper_.waitForFinished(700) || helper_.state() == QProcess::NotRunning) {
        const QByteArray output = helper_.readAllStandardOutput();
        log_text_.append(QString::fromUtf8(output));
        const QString message = QStringLiteral("winws завершился при запуске: ")
                                + tailText(output, 1500);
        if (error != nullptr) {
            *error = message;
        }
        started_ = false;
        return false;
    }
    started_ = true;
    appendError(QStringLiteral("winws запущен: ") + command_line_);
    return true;
}

void NfqwsRunner::stop()
{
    if (helper_.state() != QProcess::NotRunning) {
        helper_.terminate();
        if (!helper_.waitForFinished(2000)) {
            helper_.kill();
            helper_.waitForFinished(2000);
        }
    }
    log_text_.append(QString::fromUtf8(helper_.readAllStandardOutput()));
    started_ = false;
}

bool NfqwsRunner::running() const
{
    return started_ && helper_.state() != QProcess::NotRunning;
}

QString NfqwsRunner::log() const
{
    return log_text_.trimmed();
}

QString NfqwsRunner::lastCommandLine() const
{
    return command_line_;
}

void NfqwsRunner::appendError(const QString& message)
{
    log_text_.append(message);
    log_text_.append(QLatin1Char('\n'));
}

int runInternalHelper(QCoreApplication&)
{
    return 1;
}

}  // namespace zapret
