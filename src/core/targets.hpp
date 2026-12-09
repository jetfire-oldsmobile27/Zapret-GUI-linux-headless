#pragma once

#include "core/types.hpp"

#include <QStringList>
#include <QVector>

namespace zapret::targets {

[[nodiscard]] QStringList defaultTargetUrls();
[[nodiscard]] QVector<Target> defaultTargets();
[[nodiscard]] QVector<Target> parseTargets(const QStringList& values,
                                           bool include_quic,
                                           QString* error = nullptr);

}  // namespace zapret::targets
