#include "core/hostlist.hpp"

#include <QSet>

#include <algorithm>

namespace zapret::hostlist {

namespace {

#include "hosts_data.inc"

bool belongs(const QString& host, const QSet<QString>& domains)
{
    for (const QString& domain : domains) {
        if (host == domain || host.endsWith(QLatin1Char('.') + domain)) {
            return true;
        }
    }
    return false;
}

QStringList sortedValues(const QSet<QString>& values)
{
    QStringList result = values.values();
    std::sort(result.begin(), result.end());
    return result;
}

}  // namespace

QString telegramWebIp()
{
    return kTelegramWebIp;
}

QString discordMediaIp()
{
    return kDiscordMediaIp;
}

bool belongsToService(const QString& host, const QString& service)
{
    if (service == QStringLiteral("youtube")) {
        return belongs(host, kYoutubeDomains);
    }
    if (service == QStringLiteral("discord")) {
        return belongs(host, kDiscordDomains);
    }
    if (service == QStringLiteral("telegram")) {
        return belongs(host, kTelegramDomains);
    }
    if (service == QStringLiteral("xbox")) {
        return belongs(host, kXboxDomains);
    }
    return false;
}

QString serviceForHost(const QString& host)
{
    if (belongs(host, kYoutubeDomains)) {
        return QStringLiteral("youtube");
    }
    if (belongs(host, kDiscordDomains)) {
        return QStringLiteral("discord");
    }
    if (belongs(host, kTelegramDomains)) {
        return QStringLiteral("telegram");
    }
    if (belongs(host, kXboxDomains)) {
        return QStringLiteral("xbox");
    }
    return QStringLiteral("custom");
}

QStringList expandedHosts(const QVector<Target>& targets)
{
    QSet<QString> hosts;
    for (const Target& target : targets) {
        hosts.insert(target.hostname_);
    }

    bool has_youtube = false;
    bool has_discord = false;
    bool has_telegram = false;
    bool has_xbox = false;
    for (const QString& host : hosts) {
        has_youtube = has_youtube || belongs(host, kYoutubeDomains);
        has_discord = has_discord || belongs(host, kDiscordDomains);
        has_telegram = has_telegram || belongs(host, kTelegramDomains);
        has_xbox = has_xbox || belongs(host, kXboxDomains);
    }
    if (has_youtube) {
        hosts.unite(kYoutubeDomains);
    }
    if (has_discord) {
        hosts.unite(kDiscordDomains);
        hosts.unite(kDiscordCoverDomains);
    }
    if (has_telegram) {
        hosts.unite(kTelegramDomains);
    }
    if (has_xbox) {
        hosts.unite(kXboxDomains);
    }
    return sortedValues(hosts);
}

QHash<QString, QVector<Target>> groupedTargets(const QVector<Target>& targets)
{
    QHash<QString, QVector<Target>> groups;
    for (const Target& target : targets) {
        const QString profile = target.profile_.isEmpty() ? target.service_ : target.profile_;
        groups[profile].append(target);
    }
    return groups;
}

QStringList profileHosts(const QString& profile, const QVector<Target>& targets)
{
    if (profile == QStringLiteral("discord_app")) {
        QSet<QString> hosts = kDiscordDomains;
        for (const QString& domain : kDiscordUpdateDomains) {
            hosts.remove(domain);
        }
        hosts.unite(kDiscordCoverDomains);
        // hostlists match subdomains by default; ^ makes these two exact.
        hosts.remove(QStringLiteral("discord.com"));
        hosts.remove(QStringLiteral("discordapp.net"));
        hosts.insert(QStringLiteral("^discord.com"));
        hosts.insert(QStringLiteral("^discordapp.net"));
        for (const Target& target : targets) {
            const QString host = (target.hostname_ == QStringLiteral("discord.com")
                                      || target.hostname_ == QStringLiteral("discordapp.net"))
                                     ? QLatin1Char('^') + target.hostname_
                                     : target.hostname_;
            hosts.insert(host);
        }
        return sortedValues(hosts);
    }
    if (profile == QStringLiteral("discord_update")) {
        return sortedValues(kDiscordUpdateDomains);
    }
    return expandedHosts(targets);
}

QHash<QString, QString> hostOverrides(const QVector<Target>& targets)
{
    QHash<QString, QString> overrides;
    bool has_telegram = false;
    bool has_discord = false;
    for (const Target& target : targets) {
        has_telegram = has_telegram || target.service_ == QStringLiteral("telegram");
        has_discord = has_discord || target.service_ == QStringLiteral("discord");
    }
    if (has_telegram) {
        for (const QString& domain : kTelegramDomains) {
            overrides.insert(domain, kTelegramWebIp);
        }
    }
    if (has_discord) {
        for (int index = 10000; index < 10200; ++index) {
            overrides.insert(QStringLiteral("finland%1.discord.media").arg(index), kDiscordMediaIp);
        }
    }
    return overrides;
}

}  // namespace zapret::hostlist
