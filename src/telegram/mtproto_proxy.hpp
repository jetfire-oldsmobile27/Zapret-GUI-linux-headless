#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <memory>

namespace zapret::telegram {

struct ProxyState;

struct TelegramProxyOptions final {
    QString host_{QStringLiteral("127.0.0.1")};
    quint16 port_{1443};
    QByteArray secret_{};  // exactly 16 raw bytes
    bool auto_open_{true};
};

class MtprotoProxy final {
public:
    MtprotoProxy();
    ~MtprotoProxy();

    MtprotoProxy(const MtprotoProxy&) = delete;
    MtprotoProxy& operator=(const MtprotoProxy&) = delete;

    [[nodiscard]] bool start(const TelegramProxyOptions& options, QString* error = nullptr);
    void stop();
    [[nodiscard]] bool isRunning() const;
    [[nodiscard]] QString link() const;
    [[nodiscard]] QStringList takeLog();

    [[nodiscard]] static QByteArray generateSecret();
    [[nodiscard]] static QString secretToHex(const QByteArray& secret);
    [[nodiscard]] static QByteArray secretFromHex(const QString& hex);

private:
    std::shared_ptr<ProxyState> state_{};
};

}  // namespace zapret::telegram
