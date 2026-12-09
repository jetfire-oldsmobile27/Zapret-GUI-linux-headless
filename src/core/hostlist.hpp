#pragma once

#include "core/types.hpp"

#include <QHash>
#include <QStringList>
#include <QVector>

namespace zapret::hostlist {

[[nodiscard]] QString telegramWebIp();
[[nodiscard]] QString discordMediaIp();

[[nodiscard]] bool belongsToService(const QString& host, const QString& service);
[[nodiscard]] QString serviceForHost(const QString& host);

[[nodiscard]] QStringList expandedHosts(const QVector<Target>& targets);
[[nodiscard]] QHash<QString, QVector<Target>> groupedTargets(const QVector<Target>& targets);
[[nodiscard]] QStringList profileHosts(const QString& profile,
                                       const QVector<Target>& targets);
[[nodiscard]] QHash<QString, QString> hostOverrides(const QVector<Target>& targets);

}  // namespace zapret::hostlist
