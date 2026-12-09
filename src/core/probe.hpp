#pragma once

#include "core/types.hpp"

#include <QVector>

namespace zapret {

struct ProbeRequest final {
    Target target_{};
    Protocol protocol_{Protocol::Https};
    QString validator_{QStringLiteral("curl")};
};

class ProbeRunner final {
public:
    explicit ProbeRunner(double timeout_seconds = 5.0);

    [[nodiscard]] ProbeResult probe(const Target& target, const QString& validator) const;
    [[nodiscard]] QVector<ProbeResult> probeMany(const QVector<ProbeRequest>& requests,
                                                 int workers = 4) const;

    [[nodiscard]] double timeout() const { return timeout_seconds_; }
    void setTimeout(double value) { timeout_seconds_ = value < 1.0 ? 1.0 : value; }

private:
    [[nodiscard]] ProbeResult curlProbe(const Target& target, const QString& validator) const;
    [[nodiscard]] ProbeResult nativeProbe(const Target& target) const;
    [[nodiscard]] ProbeResult websocketProbe(const Target& target) const;
    [[nodiscard]] ProbeResult discordUpdateProbe(const Target& target) const;

    double timeout_seconds_{5.0};
};

}  // namespace zapret
