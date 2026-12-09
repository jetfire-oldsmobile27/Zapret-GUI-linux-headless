#pragma once

#include "core/types.hpp"

#include <optional>

namespace zapret::catalog {

[[nodiscard]] const QVector<Strategy>& tcpStrategies();
[[nodiscard]] const QVector<Strategy>& quicStrategies();
[[nodiscard]] const QHash<QString, QStringList>& fastTcpByService();

[[nodiscard]] std::optional<Strategy> tcpStrategyById(const QString& id);
[[nodiscard]] QVector<Strategy> strategiesFor(Protocol protocol,
                                              const QString& service = QStringLiteral("custom"));
[[nodiscard]] QVector<Strategy> refinementsFor(const Strategy& strategy);

}  // namespace zapret::catalog
