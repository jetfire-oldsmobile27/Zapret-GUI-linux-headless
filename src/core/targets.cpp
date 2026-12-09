#include "core/targets.hpp"

#include "core/hostlist.hpp"

#include <QHostAddress>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

namespace zapret::targets {

namespace {

const QStringList kKnownHttp3Suffixes{
    QStringLiteral("google.com"),
    QStringLiteral("googlevideo.com"),
    QStringLiteral("youtube.com"),
    QStringLiteral("youtu.be"),
    QStringLiteral("cloudflare.com"),
    QStringLiteral("facebook.com"),
};

bool supportsHttp3(const QString& hostname)
{
    return std::any_of(kKnownHttp3Suffixes.cbegin(), kKnownHttp3Suffixes.cend(),
                       [&hostname](const QString& suffix) {
                           return hostname == suffix
                                  || hostname.endsWith(QLatin1Char('.') + suffix);
                       });
}

QVector<Target> expandServiceTargets(const QVector<Target>& targets)
{
    bool has_discord = false;
    bool has_telegram = false;
    bool has_xbox = false;
    for (const Target& target : targets) {
        has_discord = has_discord || target.service_ == QStringLiteral("discord");
        has_telegram = has_telegram || target.service_ == QStringLiteral("telegram");
        has_xbox = has_xbox || target.service_ == QStringLiteral("xbox");
    }

    const QVector<Target> discord_targets{
        Target{.url_ = QStringLiteral("https://discord.com/api/v10/gateway"),
               .hostname_ = QStringLiteral("discord.com"),
               .protocols_ = {Protocol::Https},
               .service_ = QStringLiteral("discord"),
               .profile_ = QStringLiteral("discord_app"),
               .validator_ = QStringLiteral("curl")},
        Target{.url_ = QStringLiteral("wss://gateway.discord.gg/?v=10&encoding=json"),
               .hostname_ = QStringLiteral("gateway.discord.gg"),
               .protocols_ = {Protocol::Https},
               .service_ = QStringLiteral("discord"),
               .profile_ = QStringLiteral("discord_app"),
               .validator_ = QStringLiteral("websocket")},
        Target{.url_ = QStringLiteral("https://cdn.discordapp.com/embed/avatars/0.png"),
               .hostname_ = QStringLiteral("cdn.discordapp.com"),
               .protocols_ = {Protocol::Https},
               .service_ = QStringLiteral("discord"),
               .profile_ = QStringLiteral("discord_app"),
               .validator_ = QStringLiteral("curl")},
        Target{.url_ = QStringLiteral(
                    "https://updates.discord.com/distributions/app/manifests/latest"
                    "?channel=stable&platform=win&arch=x64"),
               .hostname_ = QStringLiteral("updates.discord.com"),
               .protocols_ = {Protocol::Https},
               .service_ = QStringLiteral("discord"),
               .profile_ = QStringLiteral("discord_update"),
               .validator_ = QStringLiteral("discord_update")},
    };

    QVector<Target> expanded;
    bool discord_added = false;
    for (const Target& target : targets) {
        if (target.service_ != QStringLiteral("discord")) {
            expanded.append(target);
        } else if (!discord_added) {
            expanded.append(discord_targets);
            discord_added = true;
        }
    }

    if (has_telegram) {
        const QString resolve_ip = hostlist::telegramWebIp();
        expanded.append(Target{.url_ = QStringLiteral("https://web.telegram.org/k/"),
                               .hostname_ = QStringLiteral("web.telegram.org"),
                               .protocols_ = {Protocol::Https},
                               .service_ = QStringLiteral("telegram"),
                               .profile_ = QStringLiteral("telegram"),
                               .validator_ = QStringLiteral("curl"),
                               .resolve_ip_ = resolve_ip});
        expanded.append(Target{.url_ = QStringLiteral("wss://kws2.web.telegram.org/apiws"),
                               .hostname_ = QStringLiteral("kws2.web.telegram.org"),
                               .protocols_ = {Protocol::Https},
                               .service_ = QStringLiteral("telegram"),
                               .profile_ = QStringLiteral("telegram"),
                               .validator_ = QStringLiteral("websocket"),
                               .resolve_ip_ = resolve_ip,
                               .alternative_group_ = QStringLiteral("telegram-websocket")});
        expanded.append(Target{.url_ = QStringLiteral("wss://kws4.web.telegram.org/apiws"),
                               .hostname_ = QStringLiteral("kws4.web.telegram.org"),
                               .protocols_ = {Protocol::Https},
                               .service_ = QStringLiteral("telegram"),
                               .profile_ = QStringLiteral("telegram"),
                               .validator_ = QStringLiteral("websocket"),
                               .resolve_ip_ = resolve_ip,
                               .alternative_group_ = QStringLiteral("telegram-websocket")});
    }

    if (has_xbox) {
        expanded.append(Target{.url_ = QStringLiteral("https://www.xbox.com/en-US/"),
                               .hostname_ = QStringLiteral("www.xbox.com"),
                               .protocols_ = {Protocol::Https},
                               .service_ = QStringLiteral("xbox"),
                               .profile_ = QStringLiteral("xbox"),
                               .validator_ = QStringLiteral("curl")});
        expanded.append(Target{.url_ = QStringLiteral("https://assets1.xboxlive.com/"),
                               .hostname_ = QStringLiteral("assets1.xboxlive.com"),
                               .protocols_ = {Protocol::Https},
                               .service_ = QStringLiteral("xbox"),
                               .profile_ = QStringLiteral("xbox"),
                               .validator_ = QStringLiteral("curl")});
    }

    QVector<Target> unique;
    QSet<QString> seen;
    for (const Target& target : expanded) {
        const QString key = targetKey(target.url_, target.validator_);
        if (!seen.contains(key)) {
            seen.insert(key);
            unique.append(target);
        }
    }
    return unique;
}

}  // namespace

QStringList defaultTargetUrls()
{
    return {
        QStringLiteral("https://www.youtube.com/generate_204"),
        QStringLiteral("https://discord.com/api/v10/gateway"),
        QStringLiteral("https://web.telegram.org/k/"),
        QStringLiteral("https://www.xbox.com/en-US/"),
    };
}

QVector<Target> defaultTargets()
{
    return parseTargets(defaultTargetUrls(), false);
}

QVector<Target> parseTargets(const QStringList& values, bool include_quic, QString* error)
{
    QStringList items;
    for (const QString& value : values) {
        const QStringList parts = value.split(QRegularExpression(QStringLiteral("[\\s,;]+")),
                                              Qt::SkipEmptyParts);
        items.append(parts);
    }
    if (items.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("Укажите хотя бы один домен или URL.");
        }
        return {};
    }

    QVector<Target> parsed;
    QSet<QString> seen;
    for (const QString& raw : std::as_const(items)) {
        const QString input = raw.contains(QStringLiteral("://"))
                                  ? raw
                                  : QStringLiteral("https://") + raw;
        const QUrl url(input);
        if (!url.isValid() || url.scheme() != QStringLiteral("https")
            || url.host().isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("Некорректная цель: ") + raw;
            }
            return {};
        }
        if (!url.userInfo().isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("URL с логином или паролем не поддерживается: ") + raw;
            }
            return {};
        }
        const int port = url.port(-1);
        if (port != -1 && port != 80 && port != 443) {
            if (error != nullptr) {
                *error = QStringLiteral("Поддерживаются только порты 80 и 443: ") + raw;
            }
            return {};
        }

        QString hostname = url.host().toLower();
        hostname = QUrl::toAce(hostname);
        if (hostname.isEmpty()) {
            if (error != nullptr) {
                *error = QStringLiteral("Некорректное доменное имя: ") + raw;
            }
            return {};
        }
        if (QHostAddress(hostname).isNull() == false) {
            if (error != nullptr) {
                *error = QStringLiteral("Укажите доменное имя, а не IP: ") + raw;
            }
            return {};
        }

        QUrl normalized = url;
        normalized.setHost(hostname);
        normalized.setFragment(QString());
        const QString normalized_url = normalized.toString(QUrl::FullyEncoded);

        const QString key = targetKey(normalized_url, QStringLiteral("curl"));
        if (seen.contains(key)) {
            continue;
        }
        seen.insert(key);

        Target target;
        target.url_ = normalized_url;
        target.hostname_ = hostname;
        target.protocols_ = {Protocol::Https};
        target.service_ = hostlist::serviceForHost(hostname);
        if (target.service_ == QStringLiteral("discord")) {
            target.profile_ = QStringLiteral("discord_app");
        } else if (target.service_ != QStringLiteral("custom")) {
            target.profile_ = target.service_;
        }
        if (target.service_ == QStringLiteral("telegram")) {
            target.resolve_ip_ = hostlist::telegramWebIp();
        }
        if (include_quic && supportsHttp3(hostname)) {
            target.protocols_.append(Protocol::Quic);
        }
        parsed.append(target);
    }

    if (parsed.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("Не удалось разобрать цели.");
        }
        return {};
    }

    QVector<Target> expanded = expandServiceTargets(parsed);
    if (expanded.size() > 24) {
        if (error != nullptr) {
            *error = QStringLiteral("За один поиск можно проверить не более 24 целей.");
        }
        return {};
    }
    return expanded;
}

}  // namespace zapret::targets
