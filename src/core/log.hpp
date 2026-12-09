#pragma once

#include <QFile>
#include <QString>

namespace zapret {

class Logger final {
public:
    Logger(bool quiet, bool verbose, QString file_path);
    ~Logger();

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    void info(const QString& message);
    void warn(const QString& message);
    void error(const QString& message);
    void debug(const QString& message);
    void raw(const QString& message);

    [[nodiscard]] bool verbose() const { return verbose_; }

private:
    void writeConsole(const QString& message, bool error_stream);
    void writeFile(const QString& level, const QString& message);

    bool quiet_{false};
    bool verbose_{false};
    QString file_path_{};
    QFile file_{};
};

}  // namespace zapret
