#pragma once

#include <QByteArray>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

namespace zapret {

struct ProcessResult final {
    int exit_code_{-1};
    QByteArray stdout_{};
    QByteArray stderr_{};
    bool started_{false};
    bool timed_out_{false};

    [[nodiscard]] bool ok() const { return started_ && !timed_out_ && exit_code_ == 0; }
};

// Runs a short-lived process to completion. input is written to stdin, which
// is then closed. Intended for nft, ip and curl-style command line tools.
[[nodiscard]] ProcessResult runProcess(const QString& program,
                                       const QStringList& arguments,
                                       const QByteArray& input = {},
                                       int timeout_ms = 30000,
                                       const QProcessEnvironment& environment = {},
                                       bool merged_channels = false);

[[nodiscard]] QString tailText(const QByteArray& data, int maximum_characters = 4000);
[[nodiscard]] QString quoteForLog(const QStringList& arguments);

}  // namespace zapret
