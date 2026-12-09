#include "core/log.hpp"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>

#include <cstdio>

#include <cstdio>

namespace zapret {

namespace {

void writeUtf8(std::FILE* stream, const QString& text)
{
    const QByteArray data = text.toUtf8();
    static_cast<void>(std::fwrite(data.constData(), 1, static_cast<size_t>(data.size()), stream));
    static_cast<void>(std::fputc('\n', stream));
    static_cast<void>(std::fflush(stream));
}

}  // namespace

Logger::Logger(bool quiet, bool verbose, QString file_path)
    : quiet_{quiet}
    , verbose_{verbose}
    , file_path_{std::move(file_path)}
{
    if (file_path_.isEmpty()) {
        return;
    }
    const QFileInfo info(file_path_);
    QDir().mkpath(info.absolutePath());
    file_.setFileName(file_path_);
    static_cast<void>(file_.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text));
}

Logger::~Logger()
{
    if (file_.isOpen()) {
        file_.close();
    }
}

void Logger::info(const QString& message)
{
    if (quiet_) {
        writeFile(QStringLiteral("INFO"), message);
        return;
    }
    writeConsole(message, false);
    writeFile(QStringLiteral("INFO"), message);
}

void Logger::warn(const QString& message)
{
    writeConsole(QStringLiteral("warning: ") + message, true);
    writeFile(QStringLiteral("WARN"), message);
}

void Logger::error(const QString& message)
{
    writeConsole(QStringLiteral("error: ") + message, true);
    writeFile(QStringLiteral("ERROR"), message);
}

void Logger::debug(const QString& message)
{
    writeFile(QStringLiteral("DEBUG"), message);
    if (verbose_ && !quiet_) {
        writeConsole(QStringLiteral("debug: ") + message, true);
    }
}

void Logger::raw(const QString& message)
{
    writeUtf8(stdout, message);
}

void Logger::writeConsole(const QString& message, bool error_stream)
{
    writeUtf8(error_stream ? stderr : stdout, message);
}

void Logger::writeFile(const QString& level, const QString& message)
{
    if (!file_.isOpen()) {
        return;
    }
    QTextStream stream(&file_);
    stream << QDateTime::currentDateTime().toString(Qt::ISODate) << ' ' << level << ' '
           << message << Qt::endl;
    stream.flush();
}

}  // namespace zapret
