#pragma once

#include <QString>
#include <QStringList>

namespace zapret {

struct CommandLineOptions final {
    bool headless_{false};
    bool internal_helper_{false};
    bool list_profiles_{false};
    bool check_{false};
    bool status_{false};
    bool autotune_{false};
    bool apply_{false};
    bool include_quic_{false};
    bool deep_search_{false};
    bool json_{false};
    bool version_{false};
    bool help_{false};
    bool quiet_{false};
    bool verbose_{false};
    bool telegram_proxy_{false};
    bool telegram_dialog_{false};
    QString profile_{};
    QString telegram_host_{QStringLiteral("127.0.0.1")};
    int telegram_port_{1443};
    QString telegram_secret_{};
    QString print_profile_{};
    QStringList targets_{};
    double timeout_seconds_{5.0};
    QString name_{};
    QString app_dir_{};
    QString state_dir_{};
    QString log_file_{};
};

[[nodiscard]] CommandLineOptions parseCommandLine(const QStringList& arguments,
                                                  QString* error = nullptr);
[[nodiscard]] QString usageText();

}  // namespace zapret
