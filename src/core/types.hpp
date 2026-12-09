#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

namespace zapret {

enum class Protocol {
    Https,
    Quic,
};

[[nodiscard]] constexpr QStringView protocolName(Protocol protocol) noexcept
{
    return protocol == Protocol::Quic ? u"quic" : u"https";
}

[[nodiscard]] Protocol protocolFromName(const QString& value);
[[nodiscard]] QString targetKey(const QString& url, const QString& validator);

// One probe destination. The same URL can be represented by more than one
// target when different protocol validators are required.
struct Target final {
    QString url_{};
    QString hostname_{};
    QVector<Protocol> protocols_{Protocol::Https};
    QString service_{QStringLiteral("custom")};
    QString profile_{};
    QString validator_{QStringLiteral("curl")};
    QString resolve_ip_{};
    QString alternative_group_{};
};

// A single DPI bypass primitive from the adaptive catalog.
struct Strategy final {
    QString id_{};
    QString name_{};
    QString family_{};
    Protocol protocol_{Protocol::Https};
    QStringList options_{};
    int tier_{1};
    int risk_{1};
    QString description_{};

    [[nodiscard]] QJsonObject toJson() const;
};

struct StrategyPaths final {
    QString fake_tls_{};
    QString fake_quic_{};
    QString fake_tls_max_{};
    QString fake_tls_4pda_{};
};

[[nodiscard]] QStringList renderStrategyOptions(const Strategy& strategy,
                                                const StrategyPaths& paths);

struct ProbeResult final {
    Target target_{};
    QString validator_{};
    bool success_{false};
    std::optional<int> http_code_{};
    double elapsed_{0.0};
    QString remote_ip_{};
    QString error_{};

    [[nodiscard]] QJsonObject toJson() const;
};

struct CandidateResult final {
    Strategy strategy_{};
    QVector<ProbeResult> probes_{};
    bool startup_ok_{true};
    QString error_{};
    QString profile_{};
    QVector<ProbeResult> confirmation_{};

    [[nodiscard]] int successes() const;
    [[nodiscard]] int total() const;
    [[nodiscard]] double passRate() const;
    [[nodiscard]] double meanTime() const;
    [[nodiscard]] bool passed() const;
    [[nodiscard]] QJsonObject toJson() const;
};

// Requires every ordinary target to pass and at least one member of each
// alternative group to pass.
[[nodiscard]] bool probeMatrixPassed(const QVector<ProbeResult>& probes);

struct SearchOutcome final {
    bool success_{false};
    QVector<Target> targets_{};
    QVector<ProbeResult> baseline_{};
    std::optional<Strategy> tcp_strategy_{};
    std::optional<Strategy> quic_strategy_{};
    QHash<QString, Strategy> tcp_profiles_{};
    QHash<QString, Strategy> quic_profiles_{};
    QVector<ProbeResult> validation_{};
    QVector<CandidateResult> candidates_{};
    QString confidence_{QStringLiteral("not-validated")};
    QString message_{};
    QString output_profile_{};
    QStringList failed_profiles_{};

    [[nodiscard]] QJsonObject toJson() const;
};

}  // namespace zapret
