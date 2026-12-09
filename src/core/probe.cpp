#include "core/probe.hpp"

#include "core/process.hpp"
#include "core/paths.hpp"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QDateTime>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSslSocket>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cstdio>
#include <atomic>
#include <thread>
#include <vector>

namespace zapret {

namespace {

const QString kResultMarker = QStringLiteral("__ZAPRET__");

class ProbeTrace final {
public:
    ProbeTrace(const Target& target, const QString& validator)
        : url_{target.url_}
        , validator_{validator}
    {
        timer_.start();
        std::fprintf(stderr, "[probe] start %s %s\n",
                     validator_.toUtf8().constData(), url_.toUtf8().constData());
    }

    ~ProbeTrace()
    {
        std::fprintf(stderr, "[probe] done  %s %s (%lld ms)\n",
                     validator_.toUtf8().constData(), url_.toUtf8().constData(),
                     static_cast<long long>(timer_.elapsed()));
    }

private:
    QString url_{};
    QString validator_{};
    QElapsedTimer timer_{};
};
constexpr int kWebSocketTimeoutFloorMs = 8000;

struct CurlMetadata final {
    std::optional<int> http_code_{};
    QString remote_ip_{};
    double elapsed_{0.0};
    double downloaded_{0.0};
};

CurlMetadata parseCurlMetadata(const QByteArray& output)
{
    CurlMetadata metadata;
    const int position = output.lastIndexOf(kResultMarker.toUtf8());
    if (position < 0) {
        return metadata;
    }
    const QString payload = QString::fromUtf8(output.mid(position + kResultMarker.size()))
                                .split(QLatin1Char('\n'))
                                .value(0);
    const QStringList parts = payload.split(QLatin1Char('|'));
    bool code_ok = false;
    if (!parts.isEmpty()) {
        const int code = parts.at(0).toInt(&code_ok);
        if (code_ok) {
            metadata.http_code_ = code;
        }
    }
    if (parts.size() > 1) {
        metadata.remote_ip_ = parts.at(1);
    }
    bool time_ok = false;
    if (parts.size() > 2) {
        const double elapsed = parts.at(2).toDouble(&time_ok);
        if (time_ok) {
            metadata.elapsed_ = elapsed;
        }
    }
    bool size_ok = false;
    if (parts.size() > 3) {
        const double size = parts.at(3).toDouble(&size_ok);
        if (size_ok) {
            metadata.downloaded_ = size;
        }
    }
    return metadata;
}

bool curlSucceeded(const ProcessResult& result, const CurlMetadata& metadata)
{
    const bool http_ok = metadata.http_code_.has_value()
                         && *metadata.http_code_ >= 200 && *metadata.http_code_ < 500
                         && *metadata.http_code_ != 451 && !metadata.remote_ip_.isEmpty();
    if (!http_ok) {
        return false;
    }
    if (result.exit_code_ == 0) {
        return true;
    }
    // Some Cloudflare pages ignore Range and keep transferring past the short
    // probe budget. A verified TLS response with a meaningful body is still proof.
    return result.timed_out_ && metadata.downloaded_ >= 512.0;
}

QString seconds(double value)
{
    return QString::number(value, 'f', 1);
}

QString curlBinary()
{
    return RuntimePaths::findSystemExecutable(QStringLiteral("curl"));
}

QByteArray buildWebSocketRequest(const Target& target, const QByteArray& key)
{
    const QUrl url(target.url_);
    QString path = url.path().isEmpty() ? QStringLiteral("/") : url.path();
    if (url.hasQuery()) {
        path += QLatin1Char('?') + url.query();
    }
    const bool telegram = target.service_ == QStringLiteral("telegram");
    QByteArray request;
    request += "GET " + path.toUtf8() + " HTTP/1.1\r\n";
    request += "Host: " + target.hostname_.toUtf8() + "\r\n";
    request += "Connection: Upgrade\r\n";
    request += "Upgrade: websocket\r\n";
    request += "Sec-WebSocket-Key: " + key + "\r\n";
    request += "Sec-WebSocket-Version: 13\r\n";
    if (telegram) {
        request += "Sec-WebSocket-Protocol: binary\r\n";
    }
    request += "Origin: https://";
    request += telegram ? "web.telegram.org" : "discord.com";
    request += "\r\nUser-Agent: Mozilla/5.0\r\n\r\n";
    return request;
}

QString headerValue(const QString& headers, const QString& name)
{
    const QStringList lines = headers.split(QStringLiteral("\r\n"));
    for (const QString& line : lines) {
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0) {
            continue;
        }
        if (line.left(colon).trimmed().compare(name, Qt::CaseInsensitive) == 0) {
            return line.mid(colon + 1).trimmed();
        }
    }
    return {};
}

}  // namespace

ProbeRunner::ProbeRunner(double timeout_seconds)
    : timeout_seconds_{timeout_seconds < 1.0 ? 1.0 : timeout_seconds}
{
    // The validators always bypass proxies. Letting Qt query the desktop
    // proxy configuration can spawn libproxy/gsettings/dconf and block for a
    // long time when the GUI is started through sudo without a session bus.
    QNetworkProxyFactory::setUseSystemConfiguration(false);
}

ProbeResult ProbeRunner::probe(const Target& target, const QString& validator) const
{
    const std::optional<ProbeTrace> trace =
        qEnvironmentVariableIsSet("ZAPRET_GUI_TRACE_PROBES")
            ? std::optional<ProbeTrace>{std::in_place, target, validator}
            : std::nullopt;
    if (validator == QStringLiteral("websocket")) {
        return websocketProbe(target);
    }
    if (validator == QStringLiteral("discord_update")) {
        return discordUpdateProbe(target);
    }
    if (validator == QStringLiteral("discord_browser")) {
        ProbeResult result;
        result.target_ = target;
        result.validator_ = validator;
        result.error_ = QStringLiteral(
            "Проверка Discord через браузер не поддерживается в headless-сборке.");
        return result;
    }
    if (validator == QStringLiteral("native") && target.resolve_ip_.isEmpty()) {
        return nativeProbe(target);
    }
    if (validator == QStringLiteral("http3")) {
        return curlProbe(target, QStringLiteral("http3"));
    }
    return curlProbe(target, QStringLiteral("curl"));
}

QVector<ProbeResult> ProbeRunner::probeMany(const QVector<ProbeRequest>& requests,
                                            int workers) const
{
    if (requests.isEmpty()) {
        return {};
    }
    const int thread_count = std::max(
        1, std::min({workers, 8, static_cast<int>(requests.size())}));
    std::vector<ProbeResult> buffer(static_cast<size_t>(requests.size()));
    std::atomic<int> next{0};
    std::vector<std::thread> threads;
    threads.reserve(static_cast<size_t>(thread_count));
    for (int index = 0; index < thread_count; ++index) {
        threads.emplace_back([&]() {
            for (;;) {
                const int position = next.fetch_add(1);
                if (position >= requests.size()) {
                    return;
                }
                const ProbeRequest& request = requests.at(position);
                buffer[static_cast<size_t>(position)] = probe(request.target_, request.validator_);
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }

    QVector<ProbeResult> results;
    results.reserve(requests.size());
    for (const ProbeResult& result : buffer) {
        results.append(result);
    }
    return results;
}

ProbeResult ProbeRunner::curlProbe(const Target& target, const QString& validator) const
{
    ProbeResult result;
    result.target_ = target;
    result.validator_ = validator;

    const QString curl = curlBinary();
    if (curl.isEmpty()) {
        result.error_ = QStringLiteral("curl не найден в PATH.");
        return result;
    }

    const QString timeout = seconds(timeout_seconds_);
    QStringList arguments{
        QStringLiteral("--silent"),
        QStringLiteral("--show-error"),
        QStringLiteral("--location"),
        QStringLiteral("--max-redirs"),
        QStringLiteral("3"),
        QStringLiteral("--connect-timeout"),
        timeout,
        QStringLiteral("--max-time"),
        timeout,
        validator == QStringLiteral("http3") ? QStringLiteral("--http3-only")
                                             : QStringLiteral("--http2"),
        QStringLiteral("--noproxy"),
        QStringLiteral("*"),
        QStringLiteral("--range"),
        QStringLiteral("0-2047"),
        QStringLiteral("--output"),
        QStringLiteral("/dev/null"),
        QStringLiteral("--write-out"),
        QStringLiteral("__ZAPRET__%{http_code}|%{remote_ip}|%{time_total}|%{size_download}"),
    };
    if (!target.resolve_ip_.isEmpty()) {
        arguments << QStringLiteral("--resolve")
                  << target.hostname_ + QStringLiteral(":443:") + target.resolve_ip_;
    }
    arguments << target.url_;

    const ProcessResult process = runProcess(
        curl, arguments, {}, static_cast<int>((timeout_seconds_ + 4.0) * 1000.0));
    result.elapsed_ = timeout_seconds_;
    if (!process.started_) {
        result.error_ = process.stderr_.isEmpty() ? QStringLiteral("curl не запустился.")
                                                  : tailText(process.stderr_);
        return result;
    }
    const CurlMetadata metadata = parseCurlMetadata(process.stdout_);
    result.http_code_ = metadata.http_code_;
    result.remote_ip_ = metadata.remote_ip_;
    if (metadata.elapsed_ > 0.0) {
        result.elapsed_ = metadata.elapsed_;
    }
    result.success_ = curlSucceeded(process, metadata);
    if (!result.success_) {
        result.error_ = tailText(process.stderr_, 500);
        if (result.error_.isEmpty()) {
            result.error_ = QStringLiteral("curl exit=%1, HTTP=%2")
                                .arg(process.exit_code_)
                                .arg(metadata.http_code_.value_or(0));
        }
    } else {
        result.error_.clear();
    }
    return result;
}

ProbeResult ProbeRunner::nativeProbe(const Target& target) const
{
    ProbeResult result;
    result.target_ = target;
    result.validator_ = QStringLiteral("native");

    QNetworkAccessManager manager;
    manager.setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    QNetworkRequest request(QUrl(target.url_));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, true);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("ZapretGUI/4.0"));
    request.setRawHeader("Range", "bytes=0-2047");

    QElapsedTimer timer;
    timer.start();
    QNetworkReply* reply = manager.get(request);
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&deadline, &QTimer::timeout, &loop, [&]() {
        reply->abort();
        loop.quit();
    });
    deadline.start(static_cast<int>(timeout_seconds_ * 1000.0));
    loop.exec();

    result.elapsed_ = static_cast<double>(timer.elapsed()) / 1000.0;
    const QVariant status_value = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    if (status_value.isValid()) {
        result.http_code_ = status_value.toInt();
    }
    result.success_ = result.http_code_.has_value() && *result.http_code_ >= 200
                      && *result.http_code_ < 500 && *result.http_code_ != 451;
    if (!result.success_) {
        result.error_ = reply->errorString();
        if (result.error_.isEmpty()) {
            result.error_ = QStringLiteral("native HTTP=%1").arg(result.http_code_.value_or(0));
        }
    }
    // The native validator deliberately does not resolve the host again and
    // does not read the body: the HTTP status already proves DNS/TCP/TLS, and
    // a blocking QHostInfo lookup here used to stall the whole baseline.
    delete reply;
    return result;
}

ProbeResult ProbeRunner::websocketProbe(const Target& target) const
{
    ProbeResult result;
    result.target_ = target;
    result.validator_ = QStringLiteral("websocket");

    const QUrl url(target.url_);
    QString path = url.path().isEmpty() ? QStringLiteral("/") : url.path();
    if (url.hasQuery()) {
        path += QLatin1Char('?') + url.query();
    }
    const bool telegram = target.service_ == QStringLiteral("telegram");
    const int timeout_ms = telegram ? std::max(kWebSocketTimeoutFloorMs,
                                               static_cast<int>(timeout_seconds_ * 1000.0))
                                    : static_cast<int>(timeout_seconds_ * 1000.0);
    const QString address = target.resolve_ip_.isEmpty() ? target.hostname_ : target.resolve_ip_;

    QByteArray key(16, '\0');
    for (int index = 0; index < key.size(); ++index) {
        key[index] = static_cast<char>(QRandomGenerator::system()->bounded(256));
    }
    key = key.toBase64();
    const QByteArray expected_accept = QCryptographicHash::hash(
                                           key + QByteArrayLiteral(
                                                     "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"),
                                           QCryptographicHash::Sha1)
                                           .toBase64();

    QElapsedTimer timer;
    timer.start();
    QSslSocket socket;
    socket.setPeerVerifyMode(QSslSocket::VerifyPeer);
    socket.connectToHostEncrypted(address, 443, target.hostname_);
    if (!socket.waitForEncrypted(timeout_ms)) {
        result.elapsed_ = static_cast<double>(timer.elapsed()) / 1000.0;
        result.error_ = socket.errorString();
        return result;
    }
    socket.write(buildWebSocketRequest(target, key));
    if (!socket.waitForBytesWritten(timeout_ms)) {
        result.elapsed_ = static_cast<double>(timer.elapsed()) / 1000.0;
        result.error_ = QStringLiteral("Не удалось отправить WebSocket handshake.");
        return result;
    }

    QByteArray response;
    while (!response.contains("\r\n\r\n") && response.size() < 16384
           && timer.elapsed() < timeout_ms) {
        if (!socket.waitForReadyRead(250)) {
            continue;
        }
        response.append(socket.readAll());
    }
    result.elapsed_ = static_cast<double>(timer.elapsed()) / 1000.0;
    result.remote_ip_ = socket.peerAddress().toString();
    const QString headers = QString::fromLatin1(response);
    const QString first_line = headers.split(QStringLiteral("\r\n")).value(0);
    const bool status_ok = first_line.contains(QStringLiteral(" 101 "));
    result.http_code_ = status_ok ? 101 : 0;
    const QString accept = headerValue(headers, QStringLiteral("Sec-WebSocket-Accept"));
    const bool accept_ok = accept.toLatin1() == expected_accept;
    const bool protocol_ok = !telegram
                             || headerValue(headers, QStringLiteral("Sec-WebSocket-Protocol"))
                                        .compare(QStringLiteral("binary"), Qt::CaseInsensitive)
                                    == 0;
    result.success_ = status_ok && accept_ok && protocol_ok;
    if (!result.success_) {
        if (!status_ok) {
            result.error_ = first_line.isEmpty() ? QStringLiteral("Нет ответа WebSocket.")
                                                 : first_line;
        } else if (!accept_ok) {
            result.error_ = QStringLiteral("Некорректный Sec-WebSocket-Accept.");
        } else {
            result.error_ = QStringLiteral("Telegram WebSocket не согласовал binary subprotocol.");
        }
    }
    return result;
}

ProbeResult ProbeRunner::discordUpdateProbe(const Target& target) const
{
    ProbeResult result;
    result.target_ = target;
    result.validator_ = QStringLiteral("discord_update");

    const QString curl = curlBinary();
    if (curl.isEmpty()) {
        result.error_ = QStringLiteral("curl не найден в PATH.");
        return result;
    }
    const QString timeout = seconds(timeout_seconds_);
    QStringList arguments{
        QStringLiteral("--silent"),
        QStringLiteral("--show-error"),
        QStringLiteral("--location"),
        QStringLiteral("--max-redirs"),
        QStringLiteral("3"),
        QStringLiteral("--compressed"),
        QStringLiteral("--connect-timeout"),
        timeout,
        QStringLiteral("--max-time"),
        timeout,
        QStringLiteral("--http2"),
        QStringLiteral("--noproxy"),
        QStringLiteral("*"),
        QStringLiteral("--max-filesize"),
        QStringLiteral("2097152"),
        QStringLiteral("--write-out"),
        QStringLiteral("\n__ZAPRET__%{http_code}|%{remote_ip}|%{time_total}|%{size_download}"),
    };
    if (!target.resolve_ip_.isEmpty()) {
        arguments << QStringLiteral("--resolve")
                  << target.hostname_ + QStringLiteral(":443:") + target.resolve_ip_;
    }
    arguments << target.url_;
    const ProcessResult process = runProcess(
        curl, arguments, {}, static_cast<int>((timeout_seconds_ + 5.0) * 1000.0));
    if (!process.started_) {
        result.error_ = QStringLiteral("curl не запустился.");
        return result;
    }
    const int marker = process.stdout_.lastIndexOf(kResultMarker.toUtf8());
    if (marker < 0) {
        result.error_ = tailText(process.stderr_, 500);
        if (result.error_.isEmpty()) {
            result.error_ = QStringLiteral("Не удалось получить manifest Discord.");
        }
        return result;
    }
    const QByteArray body = process.stdout_.left(marker);
    const CurlMetadata metadata = parseCurlMetadata(process.stdout_.mid(marker - 1));
    result.http_code_ = metadata.http_code_;
    result.remote_ip_ = metadata.remote_ip_;
    result.elapsed_ = metadata.elapsed_;
    if (!body.isEmpty()) {
        QJsonParseError parse_error{};
        const QJsonDocument document = QJsonDocument::fromJson(body, &parse_error);
        const QJsonObject full = document.object().value(QStringLiteral("full")).toObject();
        const QString package_url = full.value(QStringLiteral("url")).toString();
        if (parse_error.error != QJsonParseError::NoError || package_url.isEmpty()) {
            result.error_ = QStringLiteral("Не удалось разобрать manifest: ")
                            + parse_error.errorString();
            return result;
        }
        Target package;
        const QUrl parsed(package_url);
        package.url_ = package_url;
        package.hostname_ = parsed.host().toLower();
        package.service_ = QStringLiteral("discord");
        package.profile_ = QStringLiteral("discord_update");
        package.validator_ = QStringLiteral("curl");
        const ProbeResult package_probe = curlProbe(package, QStringLiteral("curl"));
        result.success_ = package_probe.success_;
        if (!result.success_) {
            result.error_ = QStringLiteral("package: ") + package_probe.error_;
        }
        return result;
    }
    result.error_ = QStringLiteral("manifest: пустой ответ.");
    return result;
}

}  // namespace zapret
