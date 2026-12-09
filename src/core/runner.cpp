#include "core/runner.hpp"

#include "core/process.hpp"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QThread>
#include <QProcessEnvironment>
#include <QSocketNotifier>
#include <QTimer>

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>

namespace zapret {

namespace {

volatile std::sig_atomic_t g_stop_requested = 0;

void handleStopSignal(int)
{
    g_stop_requested = 1;
}

QByteArray frame(const QByteArray& payload)
{
    const quint64 size = static_cast<quint64>(payload.size());
    QByteArray result(8, '\0');
    for (int index = 0; index < 8; ++index) {
        result[index] = static_cast<char>((size >> (8 * (7 - index))) & 0xffU);
    }
    result.append(payload);
    return result;
}

bool readExactly(int descriptor, char* buffer, qint64 size)
{
    qint64 offset = 0;
    while (offset < size) {
        const ssize_t received = ::read(descriptor, buffer + offset,
                                        static_cast<size_t>(size - offset));
        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (received == 0) {
            return false;
        }
        offset += received;
    }
    return true;
}

bool readFramedRequest(QByteArray* payload)
{
    char header[8]{};
    if (!readExactly(STDIN_FILENO, header, 8)) {
        return false;
    }
    quint64 size = 0;
    for (const char value : header) {
        size = (size << 8U) | static_cast<unsigned char>(value);
    }
    if (size == 0 || size > 4U * 1024U * 1024U) {
        return false;
    }
    payload->resize(static_cast<int>(size));
    return readExactly(STDIN_FILENO, payload->data(), static_cast<qint64>(size));
}

QString detectInterface(QString* error)
{
    const QString configured = qEnvironmentVariable("ZAPRET_INTERFACE");
    if (!configured.isEmpty()) {
        return configured;
    }
    for (const QString& family : {QStringLiteral("-4"), QStringLiteral("-6")}) {
        const ProcessResult result = runProcess(QStringLiteral("ip"),
                                                {family, QStringLiteral("route"),
                                                 QStringLiteral("show"),
                                                 QStringLiteral("default")},
                                                {}, 5000);
        if (!result.ok()) {
            continue;
        }
        const QStringList lines = QString::fromUtf8(result.stdout_).split(QLatin1Char('\n'),
                                                                          Qt::SkipEmptyParts);
        for (const QString& line : lines) {
            const QStringList fields = line.split(QRegularExpression(QStringLiteral("\\s+")),
                                                  Qt::SkipEmptyParts);
            for (int index = 0; index + 1 < fields.size(); ++index) {
                if (fields.at(index) == QStringLiteral("dev")) {
                    return fields.at(index + 1);
                }
            }
        }
    }
    if (error != nullptr) {
        *error = QStringLiteral(
            "Не удалось определить WAN-интерфейс. Задайте ZAPRET_INTERFACE.");
    }
    return {};
}

bool validPorts(const QStringList& ports)
{
    static const QRegularExpression pattern(QStringLiteral("^[0-9]+(?:-[0-9]+)?$"));
    if (ports.isEmpty()) {
        return false;
    }
    return std::all_of(ports.cbegin(), ports.cend(), [](const QString& port) {
        return pattern.match(port).hasMatch();
    });
}

QString uidSpecification(const QString& core_dir)
{
    struct stat info {};
    if (::stat(QFile::encodeName(core_dir).constData(), &info) != 0) {
        return QStringLiteral("0:0");
    }
    return QStringLiteral("%1:%2").arg(info.st_uid).arg(info.st_gid);
}

QString buildNftScript(const QString& table,
                       const QString& interface,
                       const QString& queue,
                       const QString& mark,
                       const QStringList& tcp_ports,
                       const QStringList& udp_ports)
{
    QStringList lines;
    lines << QStringLiteral("add table inet %1").arg(table);
    lines << QStringLiteral(
        "add chain inet %1 post { type filter hook postrouting priority mangle; policy accept; }")
                 .arg(table);
    lines << QStringLiteral(
        "add chain inet %1 pre { type filter hook prerouting priority filter; policy accept; }")
                 .arg(table);
    if (!tcp_ports.isEmpty()) {
        lines << QStringLiteral(
                     "add rule inet %1 post oifname \"%2\" meta mark and %3 == 0 tcp dport { %4 } "
                     "ct original packets 1-12 queue num %5 bypass")
                     .arg(table, interface, mark, tcp_ports.join(QStringLiteral(", ")), queue);
        lines << QStringLiteral(
                     "add rule inet %1 pre iifname \"%2\" tcp sport { %3 } "
                     "ct reply packets 1-3 queue num %4 bypass")
                     .arg(table, interface, tcp_ports.join(QStringLiteral(", ")), queue);
    }
    if (!udp_ports.isEmpty()) {
        lines << QStringLiteral(
                     "add rule inet %1 post oifname \"%2\" meta mark and %3 == 0 udp dport { %4 } "
                     "ct original packets 1-12 queue num %5 bypass")
                     .arg(table, interface, mark, udp_ports.join(QStringLiteral(", ")), queue);
    }
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

bool applyFirewall(const QJsonObject& request, QString* error)
{
    const QString table = request.value(QStringLiteral("table"))
                              .toString(QStringLiteral("zapret_gui"));
    const QString queue = request.value(QStringLiteral("queue"))
                              .toString(QStringLiteral("200"));
    const QString mark = request.value(QStringLiteral("mark"))
                             .toString(QStringLiteral("0x40000000"));
    static const QRegularExpression table_pattern(QStringLiteral("^[A-Za-z0-9_]+$"));
    static const QRegularExpression queue_pattern(QStringLiteral("^[0-9]{1,5}$"));
    static const QRegularExpression mark_pattern(
        QStringLiteral("^(?:0x[0-9a-fA-F]+|[0-9]+)$"));
    if (!table_pattern.match(table).hasMatch() || !queue_pattern.match(queue).hasMatch()
        || !mark_pattern.match(mark).hasMatch()) {
        if (error != nullptr) {
            *error = QStringLiteral("Некорректные параметры nftables/NFQUEUE.");
        }
        return false;
    }

    QString interface = request.value(QStringLiteral("interface")).toString();
    if (interface.isEmpty()) {
        interface = detectInterface(error);
        if (interface.isEmpty()) {
            return false;
        }
    }
    static const QRegularExpression interface_pattern(
        QStringLiteral("^[A-Za-z0-9_.:@-]+$"));
    if (!interface_pattern.match(interface).hasMatch()) {
        if (error != nullptr) {
            *error = QStringLiteral("Некорректное имя сетевого интерфейса.");
        }
        return false;
    }

    QStringList tcp_ports;
    for (const QJsonValue& value : request.value(QStringLiteral("tcp_ports")).toArray()) {
        tcp_ports.append(value.toString());
    }
    QStringList udp_ports;
    for (const QJsonValue& value : request.value(QStringLiteral("udp_ports")).toArray()) {
        udp_ports.append(value.toString());
    }
    if (!tcp_ports.isEmpty() && !validPorts(tcp_ports)) {
        if (error != nullptr) {
            *error = QStringLiteral("Некорректный TCP-фильтр профиля.");
        }
        return false;
    }
    if (!udp_ports.isEmpty() && !validPorts(udp_ports)) {
        if (error != nullptr) {
            *error = QStringLiteral("Некорректный UDP-фильтр профиля.");
        }
        return false;
    }
    if (tcp_ports.isEmpty() && udp_ports.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("Профиль не задаёт ни одного порта.");
        }
        return false;
    }

    // Remove a table left behind by a crashed previous run. Failure is normal
    // on the first start and must not prevent creating the new table.
    static_cast<void>(runProcess(
        QStringLiteral("nft"),
        {QStringLiteral("delete"), QStringLiteral("table"), QStringLiteral("inet"), table}, {}, 5000));

    const QString script = buildNftScript(table, interface, queue, mark, tcp_ports, udp_ports);
    const ProcessResult result = runProcess(QStringLiteral("nft"),
                                            {QStringLiteral("-f"), QStringLiteral("-")},
                                            script.toUtf8(), 15000);
    if (!result.ok()) {
        if (error != nullptr) {
            *error = QStringLiteral("nftables: ")
                     + tailText(result.stderr_ + result.stdout_, 2000);
        }
        return false;
    }
    return true;
}

void cleanupFirewall(const QString& table)
{
    static const QRegularExpression table_pattern(QStringLiteral("^[A-Za-z0-9_]+$"));
    if (!table_pattern.match(table).hasMatch()) {
        return;
    }
    static_cast<void>(runProcess(
        QStringLiteral("nft"),
        {QStringLiteral("delete"), QStringLiteral("table"), QStringLiteral("inet"), table}, {}, 5000));
}

QString pidFileName(const QJsonObject& request)
{
    return request.value(QStringLiteral("pid_file"))
        .toString(QStringLiteral("/run/zapret-gui-nfqws.pid"));
}

QString logFileName(const QJsonObject& request)
{
    return request.value(QStringLiteral("log_file")).toString();
}


bool processAlive(qint64 pid)
{
    if (pid <= 0) {
        return false;
    }
    if (::kill(static_cast<pid_t>(pid), 0) == 0) {
        return true;
    }
    return errno == EPERM;
}

bool pidFileProcessAlive(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QStringList fields = QString::fromUtf8(file.readAll()).trimmed().split(
        QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString& field : fields) {
        bool ok = false;
        const qint64 pid = field.toLongLong(&ok);
        if (ok && processAlive(pid)) {
            return true;
        }
    }
    return false;
}

QString tailOfFile(const QString& path, int maximum = 4000)
{
    if (path.isEmpty()) {
        return {};
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    file.seek(std::max<qint64>(0, file.size() - maximum));
    return QString::fromUtf8(file.readAll()).trimmed();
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
    if (RuntimePaths::isRoot()) {
        return true;
    }
    return !RuntimePaths::findSystemExecutable(QStringLiteral("pkexec")).isEmpty();
}

QString NfqwsRunner::requiredPrivilegeHint() const
{
    if (RuntimePaths::isRoot()) {
        return QStringLiteral("Запущено с правами root.");
    }
    if (!RuntimePaths::findSystemExecutable(QStringLiteral("pkexec")).isEmpty()) {
        return QStringLiteral("Для NFQUEUE потребуется подтверждение Polkit (pkexec).");
    }
    return QStringLiteral(
        "Для запуска нужен root. Установите polkit/pkexec или запустите "
        "программу через sudo.");
}

bool NfqwsRunner::start(const LaunchSpec& spec, QString* error, int ready_timeout_ms)
{
    stop();
    log_text_.clear();
    stdout_buffer_.clear();
    log_path_ = paths_.stateDir() + QStringLiteral("/nfqws.log");

    QString environment_error;
    if (!paths_.ensureStateDirectories(&environment_error)) {
        appendError(environment_error);
        if (error != nullptr) {
            *error = environment_error;
        }
        return false;
    }
    if (pidFileProcessAlive(paths_.pidFile())) {
        const QString message = QStringLiteral(
            "Уже запущен другой профиль Zapret GUI. Остановите его перед запуском нового.");
        appendError(message);
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    if (!QFileInfo(paths_.nfqws()).isExecutable()) {
        const QString message = QStringLiteral("nfqws не найден или не исполняемый: ")
                                + paths_.nfqws();
        appendError(message);
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    if (spec.tcp_ports_.isEmpty() && spec.udp_ports_.isEmpty()) {
        const QString message = QStringLiteral("Профиль не содержит портов nfqws.");
        appendError(message);
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }

    QJsonObject request;
    request.insert(QStringLiteral("nfqws"), paths_.nfqws());
    request.insert(QStringLiteral("core_dir"), paths_.coreDir());
    request.insert(QStringLiteral("log_file"), log_path_);
    request.insert(QStringLiteral("pid_file"), paths_.pidFile());
    request.insert(QStringLiteral("interface"), qEnvironmentVariable("ZAPRET_INTERFACE"));
    request.insert(QStringLiteral("queue"),
                   qEnvironmentVariable("ZAPRET_QUEUE_NUM", QStringLiteral("200")));
    request.insert(QStringLiteral("table"),
                   qEnvironmentVariable("ZAPRET_NFT_TABLE", QStringLiteral("zapret_gui")));
    request.insert(QStringLiteral("mark"),
                   qEnvironmentVariable("ZAPRET_DESYNC_MARK",
                                        QStringLiteral("0x40000000")));
    request.insert(QStringLiteral("tcp_ports"),
                   QJsonArray::fromStringList(spec.tcp_ports_));
    request.insert(QStringLiteral("udp_ports"),
                   QJsonArray::fromStringList(spec.udp_ports_));
    request.insert(QStringLiteral("arguments"),
                   QJsonArray::fromStringList(spec.arguments_));

    const QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact);
    const QString self = QCoreApplication::applicationFilePath();

    QStringList command;
    if (RuntimePaths::isRoot()) {
        command << self << QStringLiteral("--internal-helper");
    } else {
        const QString pkexec = RuntimePaths::findSystemExecutable(QStringLiteral("pkexec"));
        if (pkexec.isEmpty()) {
            const QString message = requiredPrivilegeHint();
            appendError(message);
            if (error != nullptr) {
                *error = message;
            }
            return false;
        }
        command << pkexec << self << QStringLiteral("--internal-helper");
    }

    command_line_ = quoteForLog(command);
    helper_.setProgram(command.first());
    helper_.setArguments(command.mid(1));
    helper_.setProcessChannelMode(QProcess::SeparateChannels);
    helper_.start();
    if (!helper_.waitForStarted(10000)) {
        const QString message = QStringLiteral("Не удалось запустить helper: ")
                                + helper_.errorString();
        appendError(message);
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }

    const QByteArray framed = frame(payload);
    helper_.write(framed);
    if (!helper_.waitForBytesWritten(10000)) {
        const QString message = QStringLiteral("Не удалось передать профиль helper-процессу.");
        appendError(message);
        stop();
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }

    if (!waitUntilReady(ready_timeout_ms, error)) {
        stop();
        return false;
    }
    started_ = true;
    return true;
}

bool NfqwsRunner::waitUntilReady(int timeout_ms, QString* error)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeout_ms) {
        helper_.waitForReadyRead(100);
        stdout_buffer_.append(helper_.readAllStandardOutput());
        log_text_.append(QString::fromUtf8(helper_.readAllStandardError()));
        if (stdout_buffer_.contains("READY\n")) {
            return true;
        }
        if (helper_.state() == QProcess::NotRunning) {
            QString detail = log_text_.trimmed();
            if (detail.isEmpty()) {
                detail = tailOfFile(log_path_);
            }
            if (detail.isEmpty()) {
                detail = QStringLiteral("helper завершился с кодом %1")
                             .arg(helper_.exitCode());
            }
            appendError(detail);
            if (error != nullptr) {
                *error = detail;
            }
            return false;
        }
    }
    const QString detail = QStringLiteral("nfqws не запустился за %1 мс: %2")
                               .arg(timeout_ms)
                               .arg(tailOfFile(log_path_, 2000));
    appendError(detail);
    if (error != nullptr) {
        *error = detail;
    }
    return false;
}

void NfqwsRunner::stop()
{
    if (helper_.state() == QProcess::NotRunning) {
        started_ = false;
        return;
    }
    // Closing stdin tells the privileged helper to remove the nftables table
    // and stop nfqws, even when the parent is shutting down normally.
    helper_.closeWriteChannel();
    if (!helper_.waitForFinished(8000)) {
        helper_.terminate();
        if (!helper_.waitForFinished(2000)) {
            helper_.kill();
            helper_.waitForFinished(2000);
        }
    }
    stdout_buffer_.append(helper_.readAllStandardOutput());
    log_text_.append(QString::fromUtf8(helper_.readAllStandardError()));
    started_ = false;
}

bool NfqwsRunner::running() const
{
    return started_ && helper_.state() != QProcess::NotRunning;
}

QString NfqwsRunner::log() const
{
    QString result = log_text_.trimmed();
    const QString file_tail = tailOfFile(log_path_);
    if (!file_tail.isEmpty()) {
        result += (result.isEmpty() ? QString() : QStringLiteral("\n")) + file_tail;
    }
    return result;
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

int runInternalHelper(QCoreApplication& application)
{
    QByteArray payload;
    if (!readFramedRequest(&payload)) {
        std::fprintf(stderr, "helper: cannot read request\n");
        return 1;
    }
    const QJsonDocument document = QJsonDocument::fromJson(payload);
    if (!document.isObject()) {
        std::fprintf(stderr, "helper: invalid request\n");
        return 1;
    }
    const QJsonObject request = document.object();

    if (!RuntimePaths::isRoot()) {
        std::fprintf(stderr, "helper: root privileges are required\n");
        return 1;
    }

    const QString nfqws = request.value(QStringLiteral("nfqws")).toString();
    const QString core_dir = request.value(QStringLiteral("core_dir")).toString();
    const QString table = request.value(QStringLiteral("table"))
                              .toString(QStringLiteral("zapret_gui"));
    if (nfqws.isEmpty() || !QFileInfo(nfqws).isExecutable()) {
        std::fprintf(stderr, "helper: nfqws is not executable\n");
        return 1;
    }

    QString firewall_error;
    if (!applyFirewall(request, &firewall_error)) {
        std::fprintf(stderr, "helper: %s\n", firewall_error.toUtf8().constData());
        return 1;
    }

    const QString queue = request.value(QStringLiteral("queue"))
                              .toString(QStringLiteral("200"));
    const QString mark = request.value(QStringLiteral("mark"))
                             .toString(QStringLiteral("0x40000000"));
    const QString log_file = logFileName(request);
    QProcess nfqws_process;
    nfqws_process.setProgram(nfqws);
    nfqws_process.setWorkingDirectory(core_dir);
    QStringList nfqws_arguments{
        QStringLiteral("--qnum=") + queue,
        QStringLiteral("--uid=") + uidSpecification(core_dir),
        QStringLiteral("--dpi-desync-fwmark=") + mark,
        QStringLiteral("--bind-fix4"),
        QStringLiteral("--bind-fix6"),
    };
    for (const QJsonValue& value : request.value(QStringLiteral("arguments")).toArray()) {
        nfqws_arguments.append(value.toString());
    }
    nfqws_process.setArguments(nfqws_arguments);
    if (!log_file.isEmpty()) {
        nfqws_process.setProcessChannelMode(QProcess::MergedChannels);
        nfqws_process.setStandardOutputFile(log_file);
    }
    nfqws_process.start();
    if (!nfqws_process.waitForStarted(10000)) {
        cleanupFirewall(table);
        std::fprintf(stderr, "helper: nfqws did not start\n");
        return 1;
    }
    // Sleep alone is not enough: a missing shared library makes nfqws exit
    // immediately, but QProcess does not necessarily update its state until
    // exit events are processed. waitForFinished(600) both gives a healthy
    // process its settling window and reliably detects an early loader abort.
    if (nfqws_process.waitForFinished(600)
        || nfqws_process.state() == QProcess::NotRunning) {
        cleanupFirewall(table);
        std::fprintf(stderr, "helper: nfqws exited during startup: %s\n",
                     tailOfFile(log_file).toUtf8().constData());
        return 1;
    }

    // If nfqws dies unexpectedly, the helper must remove the firewall rules
    // and let the parent observe that the profile stopped.
    QObject::connect(&nfqws_process, &QProcess::finished, &application,
                     [&application](int, QProcess::ExitStatus) { application.quit(); });

    const QString pid_file = pidFileName(request);
    if (!pid_file.isEmpty()) {
        QFile pid{pid_file};
        if (pid.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            pid.write(QStringLiteral("%1 %2\n")
                          .arg(application.applicationPid())
                          .arg(nfqws_process.processId())
                          .toUtf8());
            pid.close();
        }
    }

    std::signal(SIGINT, handleStopSignal);
    std::signal(SIGTERM, handleStopSignal);
    std::signal(SIGHUP, handleStopSignal);

    bool cleaned_up = false;
    auto cleanup = [&]() {
        if (cleaned_up) {
            return;
        }
        cleaned_up = true;
        if (nfqws_process.state() != QProcess::NotRunning) {
            nfqws_process.terminate();
            if (!nfqws_process.waitForFinished(3000)) {
                nfqws_process.kill();
                nfqws_process.waitForFinished(2000);
            }
        }
        cleanupFirewall(table);
        if (!pid_file.isEmpty()) {
            QFile::remove(pid_file);
        }
    };
    QObject::connect(&application, &QCoreApplication::aboutToQuit, &application, cleanup);

    QSocketNotifier stdin_notifier{STDIN_FILENO, QSocketNotifier::Read};
    QObject::connect(&stdin_notifier, &QSocketNotifier::activated, &application,
                     [&application](QSocketDescriptor, QSocketNotifier::Type) {
                         char scratch[256];
                         const ssize_t count = ::read(STDIN_FILENO, scratch, sizeof(scratch));
                         if (count <= 0) {
                             application.quit();
                         }
                     });

    QTimer stop_timer;
    QObject::connect(&stop_timer, &QTimer::timeout, &application, [&application]() {
        if (g_stop_requested != 0) {
            application.quit();
        }
    });
    stop_timer.start(200);

    const QByteArray ready = QByteArrayLiteral("READY\n");
    ::write(STDOUT_FILENO, ready.constData(), static_cast<size_t>(ready.size()));
    const int exit_code = application.exec();
    cleanup();
    return exit_code;
}

}  // namespace zapret
