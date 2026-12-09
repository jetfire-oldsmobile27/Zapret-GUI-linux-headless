#pragma once

#include <QByteArray>
#include <QString>

#include <openssl/ssl.h>

#include <optional>
#include <mutex>

namespace zapret::telegram {

class WebSocketClient final {
public:
    WebSocketClient();
    ~WebSocketClient();

    WebSocketClient(const WebSocketClient&) = delete;
    WebSocketClient& operator=(const WebSocketClient&) = delete;

    [[nodiscard]] bool connectToHost(const QString& host,
                                     quint16 port,
                                     const QString& path,
                                     int timeout_ms,
                                     QString* error);
    [[nodiscard]] bool sendBinary(const QByteArray& payload, QString* error);
    [[nodiscard]] std::optional<QByteArray> receive(int timeout_ms,
                                                    bool* closed,
                                                    QString* error);
    void close();

    [[nodiscard]] bool isOpen() const { return ssl_ != nullptr; }

private:
    [[nodiscard]] bool sendFrame(quint8 opcode, const QByteArray& payload, QString* error);
    [[nodiscard]] bool fillBuffer(int timeout_ms, QString* error);
    [[nodiscard]] bool parseFrame(QByteArray* message, bool* closed, QString* error);

    int fd_{-1};
    SSL_CTX* context_{nullptr};
    SSL* ssl_{nullptr};
    QByteArray buffer_{};
    QByteArray fragmented_{};
    std::recursive_mutex mutex_{};
};

}  // namespace zapret::telegram
