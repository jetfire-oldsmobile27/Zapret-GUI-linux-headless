#include "telegram/websocket_client.hpp"

#include <QDateTime>
#include <QElapsedTimer>
#include <QList>
#include <QRandomGenerator>

#include <openssl/err.h>
#include <openssl/x509v3.h>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

namespace zapret::telegram {

namespace {

bool setSocketTimeout(int fd, int timeout_ms)
{
    timeval value{};
    value.tv_sec = timeout_ms / 1000;
    value.tv_usec = (timeout_ms % 1000) * 1000;
    return ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &value, sizeof(value)) == 0
           && ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &value, sizeof(value)) == 0;
}

quint32 randomMask()
{
    return QRandomGenerator::system()->generate();
}

}  // namespace

WebSocketClient::WebSocketClient() = default;

WebSocketClient::~WebSocketClient()
{
    close();
}

bool WebSocketClient::connectToHost(const QString& host,
                                    quint16 port,
                                    const QString& path,
                                    int timeout_ms,
                                    QString* error)
{
    close();
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* addresses = nullptr;
    const QByteArray host_bytes = host.toUtf8();
    const QByteArray port_bytes = QByteArray::number(port);
    const int resolved = ::getaddrinfo(host_bytes.constData(), port_bytes.constData(),
                                       &hints, &addresses);
    if (resolved != 0 || addresses == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral("DNS: ") + QString::fromLocal8Bit(::gai_strerror(resolved));
        }
        return false;
    }

    int connected_fd = -1;
    QString last_error;
    for (addrinfo* address = addresses; address != nullptr; address = address->ai_next) {
        const int fd = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (fd < 0) {
            last_error = QString::fromLocal8Bit(::strerror(errno));
            continue;
        }
        const int flags = ::fcntl(fd, F_GETFL, 0);
        static_cast<void>(::fcntl(fd, F_SETFL, flags | O_NONBLOCK));
        const int result = ::connect(fd, address->ai_addr, address->ai_addrlen);
        if (result == 0) {
            static_cast<void>(::fcntl(fd, F_SETFL, flags));
            connected_fd = fd;
            break;
        }
        if (errno != EINPROGRESS) {
            last_error = QString::fromLocal8Bit(::strerror(errno));
            ::close(fd);
            continue;
        }
        pollfd descriptor{};
        descriptor.fd = fd;
        descriptor.events = POLLOUT;
        const int polled = ::poll(&descriptor, 1, timeout_ms);
        if (polled <= 0) {
            last_error = QStringLiteral("connect timeout");
            ::close(fd);
            continue;
        }
        int socket_error = 0;
        socklen_t length = sizeof(socket_error);
        static_cast<void>(::getsockopt(fd, SOL_SOCKET, SO_ERROR, &socket_error, &length));
        if (socket_error != 0) {
            last_error = QString::fromLocal8Bit(::strerror(socket_error));
            ::close(fd);
            continue;
        }
        static_cast<void>(::fcntl(fd, F_SETFL, flags));
        connected_fd = fd;
        break;
    }
    ::freeaddrinfo(addresses);

    if (connected_fd < 0) {
        if (error != nullptr) {
            *error = last_error.isEmpty() ? QStringLiteral("connect failed") : last_error;
        }
        return false;
    }
    fd_ = connected_fd;
    static_cast<void>(setSocketTimeout(fd_, timeout_ms));

    context_ = SSL_CTX_new(TLS_client_method());
    if (context_ == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral("SSL_CTX_new failed");
        }
        close();
        return false;
    }
    SSL_CTX_set_min_proto_version(context_, TLS1_2_VERSION);
    SSL_CTX_set_verify(context_, SSL_VERIFY_PEER, nullptr);
    if (SSL_CTX_set_default_verify_paths(context_) != 1) {
        if (error != nullptr) {
            *error = QStringLiteral("SSL trust store unavailable");
        }
        close();
        return false;
    }
    ssl_ = SSL_new(context_);
    if (ssl_ == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral("SSL_new failed");
        }
        close();
        return false;
    }
    SSL_set_fd(ssl_, fd_);
    static_cast<void>(SSL_set_tlsext_host_name(ssl_, host_bytes.constData()));
    X509_VERIFY_PARAM* verify = SSL_get0_param(ssl_);
    if (verify == nullptr
        || X509_VERIFY_PARAM_set1_host(verify, host_bytes.constData(), 0) != 1) {
        if (error != nullptr) {
            *error = QStringLiteral("SSL hostname setup failed");
        }
        close();
        return false;
    }
    ERR_clear_error();
    QElapsedTimer handshake_timer;
    handshake_timer.start();
    for (;;) {
        const int connected = SSL_connect(ssl_);
        if (connected == 1) {
            break;
        }
        const int ssl_error = SSL_get_error(ssl_, connected);
        if (ssl_error == SSL_ERROR_WANT_READ || ssl_error == SSL_ERROR_WANT_WRITE) {
            const qint64 remaining = timeout_ms - handshake_timer.elapsed();
            if (remaining <= 0) {
                if (error != nullptr) {
                    *error = QStringLiteral("TLS handshake timeout");
                }
                close();
                return false;
            }
            pollfd descriptor{};
            descriptor.fd = fd_;
            descriptor.events = ssl_error == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT;
            const int polled = ::poll(&descriptor, 1, static_cast<int>(remaining));
            if (polled <= 0) {
                if (error != nullptr) {
                    *error = QStringLiteral("TLS handshake timeout");
                }
                close();
                return false;
            }
            continue;
        }
        if (error != nullptr) {
            const unsigned long code = ERR_get_error();
            QString detail = QString::fromLocal8Bit(ERR_error_string(code, nullptr));
            if (code == 0) {
                detail = QStringLiteral("ssl_error=%1").arg(ssl_error);
            }
            *error = QStringLiteral("TLS: ") + detail;
        }
        close();
        return false;
    }

    QByteArray key(16, '\0');
    for (int index = 0; index < key.size(); ++index) {
        key[index] = static_cast<char>(QRandomGenerator::system()->bounded(256));
    }
    const QByteArray request =
        "GET " + path.toUtf8() + " HTTP/1.1\r\n"
        "Host: " + host_bytes + "\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: " + key.toBase64() + "\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "Sec-WebSocket-Protocol: binary\r\n"
        "\r\n";
    if (SSL_write(ssl_, request.constData(), request.size()) != request.size()) {
        if (error != nullptr) {
            *error = QStringLiteral("WebSocket request write failed");
        }
        close();
        return false;
    }

    QByteArray response;
    char chunk[4096];
    while (!response.contains("\r\n\r\n")) {
        const int received = SSL_read(ssl_, chunk, sizeof(chunk));
        if (received <= 0) {
            if (error != nullptr) {
                *error = QStringLiteral("WebSocket handshake read failed");
            }
            close();
            return false;
        }
        response.append(chunk, received);
        if (response.size() > 65536) {
            if (error != nullptr) {
                *error = QStringLiteral("WebSocket handshake too large");
            }
            close();
            return false;
        }
    }
    const int header_end = response.indexOf("\r\n\r\n");
    const QByteArray header = response.left(header_end);
    buffer_ = response.mid(header_end + 4);
    const int status_end = header.indexOf("\r\n");
    const QByteArray status_line = status_end >= 0 ? header.left(status_end) : header;
    const QList<QByteArray> status_parts = status_line.split(' ');
    if (status_parts.size() < 2 || status_parts.at(1) != QByteArrayLiteral("101")) {
        if (error != nullptr) {
            *error = QStringLiteral("WebSocket upgrade rejected: ")
                     + QString::fromLatin1(status_line);
        }
        close();
        return false;
    }
    return true;
}

bool WebSocketClient::sendFrame(quint8 opcode, const QByteArray& payload, QString* error)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (ssl_ == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral("WebSocket is closed");
        }
        return false;
    }
    QByteArray frame;
    frame.append(static_cast<char>(0x80U | opcode));
    const int length = payload.size();
    if (length < 126) {
        frame.append(static_cast<char>(0x80U | length));
    } else if (length <= 0xffff) {
        frame.append(static_cast<char>(0x80U | 126U));
        frame.append(static_cast<char>((length >> 8) & 0xff));
        frame.append(static_cast<char>(length & 0xff));
    } else {
        frame.append(static_cast<char>(0x80U | 127U));
        for (int byte = 7; byte >= 0; --byte) {
            frame.append(static_cast<char>((static_cast<quint64>(length) >> (8 * byte)) & 0xffU));
        }
    }
    const quint32 mask = randomMask();
    frame.append(static_cast<char>((mask >> 24) & 0xff));
    frame.append(static_cast<char>((mask >> 16) & 0xff));
    frame.append(static_cast<char>((mask >> 8) & 0xff));
    frame.append(static_cast<char>(mask & 0xff));
    const int offset = frame.size();
    frame.resize(offset + length);
    for (int index = 0; index < length; ++index) {
        frame[offset + index] = static_cast<char>(
            payload.at(index) ^ static_cast<char>((mask >> (8 * (3 - (index % 4)))) & 0xff));
    }
    int written = 0;
    while (written < frame.size()) {
        const int chunk = SSL_write(ssl_, frame.constData() + written, frame.size() - written);
        if (chunk <= 0) {
            if (error != nullptr) {
                *error = QStringLiteral("WebSocket write failed");
            }
            return false;
        }
        written += chunk;
    }
    return true;
}

bool WebSocketClient::sendBinary(const QByteArray& payload, QString* error)
{
    return sendFrame(0x2, payload, error);
}

bool WebSocketClient::fillBuffer(int timeout_ms, QString* error)
{
    if (ssl_ == nullptr) {
        if (error != nullptr) {
            *error = QStringLiteral("WebSocket is closed");
        }
        return false;
    }
    static_cast<void>(setSocketTimeout(fd_, timeout_ms));
    char chunk[65536];
    const int received = SSL_read(ssl_, chunk, sizeof(chunk));
    if (received <= 0) {
        const int ssl_error = SSL_get_error(ssl_, received);
        if (ssl_error == SSL_ERROR_ZERO_RETURN) {
            if (error != nullptr) {
                *error = QStringLiteral("WebSocket closed");
            }
        } else if (ssl_error == SSL_ERROR_WANT_READ || ssl_error == SSL_ERROR_WANT_WRITE) {
            if (error != nullptr) {
                *error = QStringLiteral("WebSocket read timeout");
            }
        } else {
            if (error != nullptr) {
                const unsigned long code = ERR_get_error();
                *error = QStringLiteral("WebSocket read failed: ")
                         + QString::fromLocal8Bit(ERR_error_string(code, nullptr));
            }
        }
        return false;
    }
    buffer_.append(chunk, received);
    return true;
}

bool WebSocketClient::parseFrame(QByteArray* message, bool* closed, QString* error)
{
    if (buffer_.size() < 2) {
        return false;
    }
    const quint8 first = static_cast<quint8>(buffer_.at(0));
    const quint8 second = static_cast<quint8>(buffer_.at(1));
    const bool final = (first & 0x80U) != 0;
    const quint8 opcode = first & 0x0fU;
    const bool masked = (second & 0x80U) != 0;
    quint64 length = second & 0x7fU;
    int offset = 2;
    if (length == 126) {
        if (buffer_.size() < offset + 2) {
            return false;
        }
        length = (static_cast<quint8>(buffer_.at(offset)) << 8)
                 | static_cast<quint8>(buffer_.at(offset + 1));
        offset += 2;
    } else if (length == 127) {
        if (buffer_.size() < offset + 8) {
            return false;
        }
        length = 0;
        for (int index = 0; index < 8; ++index) {
            length = (length << 8U) | static_cast<quint8>(buffer_.at(offset + index));
        }
        offset += 8;
    }
    if (length > 16U * 1024U * 1024U) {
        if (error != nullptr) {
            *error = QStringLiteral("WebSocket frame too large");
        }
        return false;
    }
    quint8 mask[4]{};
    if (masked) {
        if (buffer_.size() < offset + 4) {
            return false;
        }
        for (int index = 0; index < 4; ++index) {
            mask[index] = static_cast<quint8>(buffer_.at(offset + index));
        }
        offset += 4;
    }
    if (buffer_.size() < offset + static_cast<int>(length)) {
        return false;
    }
    QByteArray payload = buffer_.mid(offset, static_cast<int>(length));
    buffer_.remove(0, offset + static_cast<int>(length));
    if (masked) {
        for (int index = 0; index < payload.size(); ++index) {
            payload[index] = static_cast<char>(payload.at(index) ^ mask[index % 4]);
        }
    }

    if (opcode == 0x8) {
        *closed = true;
        return true;
    }
    if (opcode == 0x9) {
        QString ignored;
        static_cast<void>(sendFrame(0xA, payload, &ignored));
        return false;
    }
    if (opcode == 0xA) {
        return false;
    }
    if (opcode == 0x1 || opcode == 0x2) {
        if (final) {
            *message = payload;
        } else {
            fragmented_ = payload;
        }
        return final;
    }
    if (opcode == 0x0) {
        fragmented_.append(payload);
        if (final) {
            *message = fragmented_;
            fragmented_.clear();
            return true;
        }
    }
    return false;
}

std::optional<QByteArray> WebSocketClient::receive(int timeout_ms,
                                                   bool* closed,
                                                   QString* error)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    *closed = false;
    if (error != nullptr) {
        error->clear();
    }
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + timeout_ms;
    QByteArray message;
    for (;;) {
        if (parseFrame(&message, closed, error)) {
            if (*closed) {
                return std::nullopt;
            }
            return message;
        }
        if (error != nullptr && !error->isEmpty() && !error->contains(QStringLiteral("timeout"))) {
            return std::nullopt;
        }
        if (error != nullptr) {
            error->clear();
        }
        const qint64 remaining = deadline - QDateTime::currentMSecsSinceEpoch();
        if (remaining <= 0) {
            if (error != nullptr) {
                *error = QStringLiteral("WebSocket read timeout");
            }
            return std::nullopt;
        }
        if (!fillBuffer(static_cast<int>(remaining), error)) {
            return std::nullopt;
        }
    }
}

void WebSocketClient::close()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (ssl_ != nullptr) {
        static_cast<void>(SSL_shutdown(ssl_));
        SSL_free(ssl_);
        ssl_ = nullptr;
    }
    if (context_ != nullptr) {
        SSL_CTX_free(context_);
        context_ = nullptr;
    }
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    buffer_.clear();
    fragmented_.clear();
}

}  // namespace zapret::telegram
