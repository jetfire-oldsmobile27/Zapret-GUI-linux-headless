#include "telegram/mtproto_proxy.hpp"

#include "telegram/aes_ctr.hpp"
#include "telegram/websocket_client.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QHash>
#include <QRandomGenerator>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstring>
#include <functional>
#include <mutex>
#include <set>
#include <thread>

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

namespace zapret::telegram {

struct ProxyState final {
    TelegramProxyOptions options_{};
    QString link_{};
    std::atomic<bool> running_{false};
    std::atomic<int> listener_fd_{-1};
    std::mutex mutex_{};
    std::set<int> clients_{};
    QStringList log_{};
    QHash<int, QString> routes_{};
    std::atomic<quint32> route_cursor_{0};
    std::condition_variable ready_{};
    bool ready_flag_{false};
    QString start_error_{};
    std::thread listener_{};
};

namespace {

constexpr int kHandshakeLength = 64;
constexpr int kSkipLength = 8;
constexpr int kPreKeyLength = 32;
constexpr int kIvLength = 16;
constexpr int kProtoTagPosition = 56;
constexpr int kDcPosition = 60;

const QByteArray kProtoAbridged = QByteArrayLiteral("\xef\xef\xef\xef");
const QByteArray kProtoIntermediate = QByteArrayLiteral("\xee\xee\xee\xee");
const QByteArray kProtoSecure = QByteArrayLiteral("\xdd\xdd\xdd\xdd");
const QByteArray kZero64(64, '\0');

const QStringList kCfDomains{
    QStringLiteral("pclead.co.uk"),
    QStringLiteral("offshor.co.uk"),
    QStringLiteral("cakeisalie.co.uk"),
    QStringLiteral("noskomnadzor.co.uk"),
    QStringLiteral("lovetrue.co.uk"),
    QStringLiteral("sorokdva.co.uk"),
    QStringLiteral("pyatdesyatdva.co.uk"),
    QStringLiteral("kartoshka.co.uk"),
    QStringLiteral("sorokodin.co.uk"),
    QStringLiteral("pyatdesyatodin.co.uk"),
    QStringLiteral("notelega.co.uk"),
    QStringLiteral("ebally.co.uk"),
    QStringLiteral("nebally.co.uk"),
    QStringLiteral("havegreatday.co.uk"),
    QStringLiteral("pomogite.co.uk"),
    QStringLiteral("fixtelega.co.uk"),
    QStringLiteral("sadnews.co.uk"),
    QStringLiteral("onedaychamp.co.uk"),
    QStringLiteral("stopblocking.co.uk"),
    QStringLiteral("nothingthere.co.uk"),
};

QString nowStamp()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
}

QByteArray sha256(const QByteArray& data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

bool writeAll(int fd, const QByteArray& data)
{
    qint64 written = 0;
    while (written < data.size()) {
        const ssize_t chunk = ::send(fd, data.constData() + written,
                                     static_cast<size_t>(data.size() - written),
                                     MSG_NOSIGNAL);
        if (chunk <= 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        written += chunk;
    }
    return true;
}

bool readExact(int fd, char* data, int size)
{
    int received = 0;
    while (received < size) {
        const ssize_t chunk = ::recv(fd, data + received, static_cast<size_t>(size - received), 0);
        if (chunk <= 0) {
            if (chunk < 0 && errno == EINTR) {
                continue;
            }
            return false;
        }
        received += static_cast<int>(chunk);
    }
    return true;
}

QByteArray generateRelayInit(const QByteArray& proto_tag, int dc_index)
{
    static const QList<QByteArray> reserved_starts{
        QByteArrayLiteral("HEAD"), QByteArrayLiteral("POST"), QByteArrayLiteral("GET "),
        QByteArrayLiteral("\xee\xee\xee\xee"), QByteArrayLiteral("\xdd\xdd\xdd\xdd"),
        QByteArrayLiteral("\x16\x03\x01"), QByteArrayLiteral("OPTI"),
    };
    QByteArray random(kHandshakeLength, '\0');
    for (;;) {
        for (int index = 0; index < random.size(); ++index) {
            random[index] = static_cast<char>(QRandomGenerator::system()->bounded(256));
        }
        const quint8 first = static_cast<quint8>(random.at(0));
        if (first == 0xef) {
            continue;
        }
        bool reserved = false;
        for (const QByteArray& start : reserved_starts) {
            if (random.startsWith(start)) {
                reserved = true;
                break;
            }
        }
        if (reserved || random.mid(4, 4) == QByteArray(4, '\0')) {
            continue;
        }
        break;
    }
    const QByteArray enc_key = random.mid(8, 32);
    const QByteArray enc_iv = random.mid(40, 16);
    AesCtr encryptor(enc_key, enc_iv);
    const QByteArray encrypted_full = encryptor.update(random);
    QByteArray keystream_tail(8, '\0');
    for (int index = 0; index < 8; ++index) {
        keystream_tail[index] = static_cast<char>(
            static_cast<quint8>(encrypted_full.at(56 + index))
            ^ static_cast<quint8>(random.at(56 + index)));
    }
    QByteArray tail;
    tail.append(proto_tag);
    tail.append(static_cast<char>(dc_index & 0xff));
    tail.append(static_cast<char>((dc_index >> 8) & 0xff));
    tail.append(static_cast<char>(QRandomGenerator::system()->bounded(256)));
    tail.append(static_cast<char>(QRandomGenerator::system()->bounded(256)));
    for (int index = 0; index < 8; ++index) {
        random[56 + index] = static_cast<char>(
            static_cast<quint8>(tail.at(index)) ^ static_cast<quint8>(keystream_tail.at(index)));
    }
    return random;
}

class MsgSplitter final {
public:
    explicit MsgSplitter(quint32 proto)
        : proto_{proto}
    {
    }

    QVector<QByteArray> split(const QByteArray& cipher, const QByteArray& plain)
    {
        if (cipher.isEmpty()) {
            return {};
        }
        if (disabled_) {
            return {cipher};
        }
        cipher_buffer_.append(cipher);
        plain_buffer_.append(plain);
        QVector<QByteArray> parts;
        int offset = 0;
        while (offset < cipher_buffer_.size()) {
            const int packet_length = nextPacketLength(offset, plain_buffer_.size() - offset);
            if (packet_length < 0) {
                break;
            }
            if (packet_length == 0) {
                parts.append(cipher_buffer_.mid(offset));
                offset = cipher_buffer_.size();
                disabled_ = true;
                break;
            }
            parts.append(cipher_buffer_.mid(offset, packet_length));
            offset += packet_length;
        }
        if (offset > 0) {
            cipher_buffer_.remove(0, offset);
            plain_buffer_.remove(0, offset);
        }
        return parts;
    }

    QVector<QByteArray> flush()
    {
        if (cipher_buffer_.isEmpty()) {
            return {};
        }
        QVector<QByteArray> result{cipher_buffer_};
        cipher_buffer_.clear();
        plain_buffer_.clear();
        return result;
    }

private:
    int nextPacketLength(int offset, int available) const
    {
        if (available <= 0) {
            return -1;
        }
        if (proto_ == 0xefefefefU) {
            const quint8 first = static_cast<quint8>(plain_buffer_.at(offset));
            int payload = 0;
            int header = 0;
            if (first == 0x7f || first == 0xff) {
                if (available < 4) {
                    return -1;
                }
                payload = (static_cast<quint8>(plain_buffer_.at(offset + 1))
                           | (static_cast<quint8>(plain_buffer_.at(offset + 2)) << 8)
                           | (static_cast<quint8>(plain_buffer_.at(offset + 3)) << 16))
                          * 4;
                header = 4;
            } else {
                payload = (first & 0x7f) * 4;
                header = 1;
            }
            if (payload <= 0) {
                return 0;
            }
            const int total = header + payload;
            return available < total ? -1 : total;
        }
        if (available < 4) {
            return -1;
        }
        const int payload = (static_cast<quint8>(plain_buffer_.at(offset))
                             | (static_cast<quint8>(plain_buffer_.at(offset + 1)) << 8)
                             | (static_cast<quint8>(plain_buffer_.at(offset + 2)) << 16)
                             | (static_cast<quint8>(plain_buffer_.at(offset + 3)) << 24))
                            & 0x7fffffff;
        if (payload <= 0) {
            return 0;
        }
        const int total = 4 + payload;
        return available < total ? -1 : total;
    }

    quint32 proto_{0xeeeeeeeeU};
    QByteArray cipher_buffer_{};
    QByteArray plain_buffer_{};
    bool disabled_{false};
};


void appendLog(const std::shared_ptr<ProxyState>& state, const QString& message)
{
    std::lock_guard<std::mutex> lock(state->mutex_);
    state->log_.append(QStringLiteral("[%1] %2").arg(nowStamp(), message));
    while (state->log_.size() > 400) {
        state->log_.removeFirst();
    }
}

QString linkFor(const TelegramProxyOptions& options)
{
    QString host = options.host_;
    if (host == QStringLiteral("0.0.0.0")) {
        host = QStringLiteral("127.0.0.1");
    } else if (host == QStringLiteral("::")) {
        host = QStringLiteral("::1");
    }
    return QStringLiteral("tg://proxy?server=%1&port=%2&secret=%3")
        .arg(host)
        .arg(options.port_)
        .arg(MtprotoProxy::secretToHex(options.secret_));
}

QStringList directDomainsFor(int dc, bool media)
{
    if (dc == 203) {
        dc = 2;
    }
    QStringList domains;
    if (media) {
        domains.append(QStringLiteral("kws%1-1.web.telegram.org").arg(dc));
    }
    domains.append(QStringLiteral("kws%1.web.telegram.org").arg(dc));
    return domains;
}

QStringList cloudflareDomainsFor(int dc)
{
    if (dc == 203) {
        dc = 2;
    }
    QStringList domains;
    for (const QString& base : kCfDomains) {
        // Telegram's Cloudflare fronts use the regular kws{dc} host even for
        // media; only the direct Telegram route has the -1 variant.
        domains.append(QStringLiteral("kws%1.%2").arg(dc).arg(base));
    }
    return domains;
}

void closeClient(const std::shared_ptr<ProxyState>& state, int fd)
{
    {
        std::lock_guard<std::mutex> lock(state->mutex_);
        state->clients_.erase(fd);
    }
    ::shutdown(fd, SHUT_RDWR);
    ::close(fd);
}

void handleClient(const std::shared_ptr<ProxyState>& state, int fd)
{
    static const int timeout_ms = 10000;
    timeval timeout{};
    timeout.tv_sec = timeout_ms / 1000;
    timeout.tv_usec = (timeout_ms % 1000) * 1000;
    static_cast<void>(::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)));
    static_cast<void>(::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)));
    int one = 1;
    static_cast<void>(::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one)));

    QByteArray handshake(kHandshakeLength, '\0');
    if (!readExact(fd, handshake.data(), kHandshakeLength)) {
        closeClient(state, fd);
        return;
    }

    const QByteArray prekey = handshake.mid(kSkipLength, kPreKeyLength);
    const QByteArray iv = handshake.mid(kSkipLength + kPreKeyLength, kIvLength);
    const QByteArray client_key = sha256(prekey + state->options_.secret_);
    auto client_dec = std::make_unique<AesCtr>(client_key, iv);
    if (!client_dec->valid()) {
        appendLog(state, QStringLiteral("Не удалось инициализировать AES клиента"));
        closeClient(state, fd);
        return;
    }
    const QByteArray decrypted = client_dec->update(handshake);
    const QByteArray proto_tag = decrypted.mid(kProtoTagPosition, 4);
    if (proto_tag != kProtoAbridged && proto_tag != kProtoIntermediate
        && proto_tag != kProtoSecure) {
        appendLog(state, QStringLiteral("Некорректный MTProto handshake"));
        closeClient(state, fd);
        return;
    }
    const int dc_raw = static_cast<qint16>(
        static_cast<quint8>(decrypted.at(kDcPosition))
        | (static_cast<quint8>(decrypted.at(kDcPosition + 1)) << 8));
    const int dc = std::abs(dc_raw);
    const bool media = dc_raw < 0;

    QByteArray reversed = prekey + iv;
    std::reverse(reversed.begin(), reversed.end());
    const QByteArray client_enc_key = sha256(reversed.left(32) + state->options_.secret_);
    auto client_enc = std::make_unique<AesCtr>(client_enc_key, reversed.mid(32, 16));
    if (!client_enc->valid()) {
        closeClient(state, fd);
        return;
    }
    static_cast<void>(client_enc->update(kZero64));

    const QByteArray relay_init = generateRelayInit(proto_tag, media ? -dc : dc);
    const QByteArray relay_enc_key = relay_init.mid(8, 32);
    const QByteArray relay_enc_iv = relay_init.mid(40, 16);
    auto tg_enc = std::make_unique<AesCtr>(relay_enc_key, relay_enc_iv);
    QByteArray relay_reversed = relay_init.mid(8, 48);
    std::reverse(relay_reversed.begin(), relay_reversed.end());
    auto tg_dec = std::make_unique<AesCtr>(relay_reversed.left(32), relay_reversed.mid(32, 16));
    if (!tg_enc->valid() || !tg_dec->valid()) {
        closeClient(state, fd);
        return;
    }
    static_cast<void>(tg_enc->update(kZero64));

    QString upstream_error;
    auto websocket = std::make_shared<WebSocketClient>();
    bool connected = false;
    QStringList domains = directDomainsFor(dc, media);
    QStringList cloudflare = cloudflareDomainsFor(dc);
    if (!cloudflare.isEmpty()) {
        const quint32 offset = state->route_cursor_.fetch_add(1) % static_cast<quint32>(cloudflare.size());
        std::rotate(cloudflare.begin(), cloudflare.begin() + static_cast<int>(offset), cloudflare.end());
        domains.append(cloudflare);
    }
    QString cached_route;
    {
        std::lock_guard<std::mutex> lock(state->mutex_);
        cached_route = state->routes_.value(dc);
    }
    if (!cached_route.isEmpty()) {
        domains.removeAll(cached_route);
        domains.prepend(cached_route);
    }
    QStringList failures;
    const bool trace_routes = qEnvironmentVariableIsSet("ZAPRET_TELEGRAM_TRACE");
    QElapsedTimer route_timer;
    route_timer.start();
    constexpr int kRouteBudgetMs = 12000;
    for (const QString& domain : domains) {
        if (!state->running_.load()) {
            break;
        }
        const qint64 remaining = kRouteBudgetMs - route_timer.elapsed();
        if (remaining <= 0) {
            break;
        }
        const int route_timeout = static_cast<int>(std::min<qint64>(3500, remaining));
        QString error;
        if (!websocket->connectToHost(domain, 443, QStringLiteral("/apiws"), route_timeout, &error)) {
            upstream_error = error;
            failures.append(domain + QStringLiteral(": ") + error);
            if (trace_routes) {
                appendLog(state, QStringLiteral("DC%1: %2 — %3").arg(dc).arg(domain, error));
            }
            continue;
        }
        connected = true;
        {
            std::lock_guard<std::mutex> lock(state->mutex_);
            state->routes_.insert(dc, domain);
        }
        appendLog(state, QStringLiteral("DC%1%2: WebSocket %3")
                             .arg(dc)
                             .arg(media ? QStringLiteral(" media") : QString())
                             .arg(domain));
        break;
    }
    if (!connected) {
        if (!cached_route.isEmpty()) {
            std::lock_guard<std::mutex> lock(state->mutex_);
            state->routes_.remove(dc);
        }
        const QString first_error = failures.isEmpty() ? upstream_error
                                                       : failures.first();
        appendLog(state, QStringLiteral("DC%1: не удалось подключиться к Telegram WS "
                                        "(%2 маршрутов): %3")
                             .arg(dc)
                             .arg(failures.size())
                             .arg(first_error));
        closeClient(state, fd);
        return;
    }
    if (!websocket->sendBinary(relay_init, &upstream_error)) {
        appendLog(state, QStringLiteral("DC%1: relay init не отправлен: %2")
                             .arg(dc)
                             .arg(upstream_error));
        closeClient(state, fd);
        return;
    }

    MsgSplitter splitter(proto_tag == kProtoAbridged ? 0xefefefefU : 0xeeeeeeeeU);
    std::atomic<bool> connection_done{false};
    auto downstream = std::thread([state, fd, websocket, &connection_done, &tg_dec,
                                   &client_enc, dc]() {
        while (state->running_.load() && !connection_done.load()) {
            bool closed = false;
            QString error;
            const auto message = websocket->receive(1000, &closed, &error);
            if (closed || !message.has_value()) {
                if (!closed && error.contains(QStringLiteral("timeout"))) {
                    continue;
                }
                if (!error.isEmpty()) {
                    appendLog(state, QStringLiteral("DC%1 upstream: %2").arg(dc).arg(error));
                }
                break;
            }
            const QByteArray plain = tg_dec->update(*message);
            const QByteArray output = client_enc->update(plain);
            if (!writeAll(fd, output)) {
                break;
            }
        }
        connection_done.store(true);
        ::shutdown(fd, SHUT_RDWR);
        websocket->close();
    });

    while (state->running_.load() && !connection_done.load()) {
        char chunk[65536];
        const ssize_t received = ::recv(fd, chunk, sizeof(chunk), 0);
        if (received <= 0) {
            if (received < 0 && errno == EINTR) {
                continue;
            }
            break;
        }
        const QByteArray plain = client_dec->update(QByteArray(chunk, static_cast<int>(received)));
        const QByteArray encrypted = tg_enc->update(plain);
        const QVector<QByteArray> parts = splitter.split(encrypted, plain);
        bool send_failed = false;
        for (const QByteArray& part : parts) {
            QString error;
            if (!websocket->sendBinary(part, &error)) {
                appendLog(state, QStringLiteral("DC%1 upstream send: %2").arg(dc).arg(error));
                send_failed = true;
                break;
            }
        }
        if (send_failed) {
            break;
        }
    }
    connection_done.store(true);
    ::shutdown(fd, SHUT_RDWR);
    websocket->close();
    if (downstream.joinable()) {
        downstream.join();
    }
    closeClient(state, fd);
}

void listenerMain(const std::shared_ptr<ProxyState>& state)
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    addrinfo* addresses = nullptr;
    const QByteArray host = state->options_.host_.toUtf8();
    const QByteArray port = QByteArray::number(state->options_.port_);
    const int resolved = ::getaddrinfo(host.isEmpty() ? nullptr : host.constData(),
                                       port.constData(), &hints, &addresses);
    if (resolved != 0 || addresses == nullptr) {
        {
            std::lock_guard<std::mutex> lock(state->mutex_);
            state->start_error_ = QStringLiteral("Не удалось разрешить адрес прослушивания");
            state->ready_flag_ = true;
            state->running_.store(false);
        }
        state->ready_.notify_all();
        return;
    }
    int listen_fd = -1;
    QString bind_error;
    for (addrinfo* address = addresses; address != nullptr; address = address->ai_next) {
        const int fd = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (fd < 0) {
            bind_error = QString::fromLocal8Bit(::strerror(errno));
            continue;
        }
        const int one = 1;
        static_cast<void>(::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)));
        if (::bind(fd, address->ai_addr, address->ai_addrlen) == 0 && ::listen(fd, 64) == 0) {
            listen_fd = fd;
            break;
        }
        bind_error = QString::fromLocal8Bit(::strerror(errno));
        ::close(fd);
    }
    ::freeaddrinfo(addresses);
    if (listen_fd < 0) {
        {
            std::lock_guard<std::mutex> lock(state->mutex_);
            state->start_error_ = QStringLiteral("Не удалось открыть порт %1: %2")
                                      .arg(state->options_.port_)
                                      .arg(bind_error);
            state->ready_flag_ = true;
            state->running_.store(false);
        }
        state->ready_.notify_all();
        return;
    }
    state->listener_fd_.store(listen_fd);
    {
        std::lock_guard<std::mutex> lock(state->mutex_);
        state->ready_flag_ = true;
    }
    state->ready_.notify_all();

    while (state->running_.load()) {
        sockaddr_storage peer{};
        socklen_t peer_length = sizeof(peer);
        const int client = ::accept(listen_fd, reinterpret_cast<sockaddr*>(&peer), &peer_length);
        if (client < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (!state->running_.load()) {
                break;
            }
            continue;
        }
        {
            std::lock_guard<std::mutex> lock(state->mutex_);
            state->clients_.insert(client);
        }
        std::thread([state, client]() { handleClient(state, client); }).detach();
    }
    ::close(listen_fd);
    state->listener_fd_.store(-1);
}

}  // namespace

MtprotoProxy::MtprotoProxy() = default;

MtprotoProxy::~MtprotoProxy()
{
    stop();
}

QByteArray MtprotoProxy::generateSecret()
{
    QByteArray secret(16, '\0');
    for (int index = 0; index < secret.size(); ++index) {
        secret[index] = static_cast<char>(QRandomGenerator::system()->bounded(256));
    }
    return secret;
}

QString MtprotoProxy::secretToHex(const QByteArray& secret)
{
    return QString::fromLatin1(secret.toHex());
}

QByteArray MtprotoProxy::secretFromHex(const QString& hex)
{
    return QByteArray::fromHex(hex.trimmed().toLatin1());
}

bool MtprotoProxy::start(const TelegramProxyOptions& options, QString* error)
{
    stop();
    bool ok = false;
    const QHostAddress address(options.host_);
    if (address.isNull()) {
        if (error != nullptr) {
            *error = QStringLiteral("Некорректный адрес прослушивания.");
        }
        return false;
    }
    if (options.port_ == 0) {
        if (error != nullptr) {
            *error = QStringLiteral("Некорректный порт.");
        }
        return false;
    }
    if (options.secret_.size() != 16) {
        if (error != nullptr) {
            *error = QStringLiteral("MTProto secret должен содержать 16 байт.");
        }
        return false;
    }

    state_ = std::make_shared<ProxyState>();
    state_->options_ = options;
    state_->link_ = linkFor(options);
    state_->running_.store(true);
    state_->listener_ = std::thread([state = state_]() { listenerMain(state); });
    std::unique_lock<std::mutex> lock(state_->mutex_);
    if (!state_->ready_.wait_for(lock, std::chrono::seconds(5),
                                 [state = state_]() { return state->ready_flag_; })) {
        lock.unlock();
        if (error != nullptr) {
            *error = QStringLiteral("Таймаут запуска MTProto proxy.");
        }
        stop();
        return false;
    }
    QString start_error = state_->start_error_;
    ok = start_error.isEmpty() && state_->running_.load();
    lock.unlock();
    if (!ok) {
        if (error != nullptr) {
            *error = start_error.isEmpty() ? QStringLiteral("MTProto proxy не запустился.")
                                           : start_error;
        }
        stop();
        return false;
    }
    appendLog(state_, QStringLiteral("MTProto proxy слушает %1:%2, secret %3")
                          .arg(options.host_)
                          .arg(options.port_)
                          .arg(secretToHex(options.secret_)));
    return true;
}

void MtprotoProxy::stop()
{
    if (!state_) {
        return;
    }
    state_->running_.store(false);
    const int listener = state_->listener_fd_.load();
    if (listener >= 0) {
        ::shutdown(listener, SHUT_RDWR);
    }
    std::set<int> clients;
    {
        std::lock_guard<std::mutex> lock(state_->mutex_);
        clients = state_->clients_;
    }
    for (const int client : clients) {
        ::shutdown(client, SHUT_RDWR);
    }
    if (state_->listener_.joinable()) {
        state_->listener_.join();
    }
    state_.reset();
}

bool MtprotoProxy::isRunning() const
{
    return state_ && state_->running_.load();
}

QString MtprotoProxy::link() const
{
    return state_ ? state_->link_ : QString();
}

QStringList MtprotoProxy::takeLog()
{
    if (!state_) {
        return {};
    }
    std::lock_guard<std::mutex> lock(state_->mutex_);
    QStringList result = state_->log_;
    state_->log_.clear();
    return result;
}

}  // namespace zapret::telegram
