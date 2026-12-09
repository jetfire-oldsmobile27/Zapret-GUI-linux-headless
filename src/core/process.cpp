#include "core/process.hpp"

#include <QProcess>

namespace zapret {

ProcessResult runProcess(const QString& program,
                         const QStringList& arguments,
                         const QByteArray& input,
                         int timeout_ms,
                         const QProcessEnvironment& environment,
                         bool merged_channels)
{
    ProcessResult result;
    QProcess process;
    if (!environment.isEmpty()) {
        process.setProcessEnvironment(environment);
    }
    if (merged_channels) {
        process.setProcessChannelMode(QProcess::MergedChannels);
    }

    process.setProgram(program);
    process.setArguments(arguments);
    process.start();
    result.started_ = process.waitForStarted(10000);
    if (!result.started_) {
        result.stderr_ = process.errorString().toUtf8();
        return result;
    }

    if (!input.isEmpty()) {
        process.write(input);
        process.waitForBytesWritten(10000);
    }
    process.closeWriteChannel();

    if (!process.waitForFinished(timeout_ms)) {
        result.timed_out_ = process.state() != QProcess::NotRunning;
        if (process.state() != QProcess::NotRunning) {
            process.terminate();
            if (!process.waitForFinished(2000)) {
                process.kill();
                process.waitForFinished(2000);
            }
        }
    }

    result.exit_code_ = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    if (merged_channels) {
        result.stdout_ = process.readAllStandardOutput();
    } else {
        result.stdout_ = process.readAllStandardOutput();
        result.stderr_ = process.readAllStandardError();
    }
    return result;
}

QString tailText(const QByteArray& data, int maximum_characters)
{
    const QString text = QString::fromUtf8(data).trimmed();
    if (text.size() <= maximum_characters) {
        return text;
    }
    return QStringLiteral("...") + text.right(maximum_characters);
}

QString quoteForLog(const QStringList& arguments)
{
    QStringList quoted;
    quoted.reserve(arguments.size());
    for (const QString& argument : arguments) {
        if (argument.contains(QLatin1Char(' ')) || argument.contains(QLatin1Char('\t'))
            || argument.contains(QLatin1Char('"'))) {
            QString escaped = argument;
            escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
            quoted.append(QLatin1Char('"') + escaped + QLatin1Char('"'));
        } else {
            quoted.append(argument);
        }
    }
    return quoted.join(QLatin1Char(' '));
}

}  // namespace zapret
