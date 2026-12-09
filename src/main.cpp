#include "cli.hpp"
#include "core/runner.hpp"
#include "headless.hpp"
#include "version.hpp"

#ifdef ZAPRETGUI_HAS_GUI
#include "ui/main_window.hpp"

#include <QApplication>
#include <QColor>
#include <QFont>
#include <QPalette>
#include <QStyleFactory>
#endif

#include <QCoreApplication>
#include <cstdio>

namespace {

void printUtf8(std::FILE* stream, const QString& text)
{
    const QByteArray data = text.toUtf8();
    static_cast<void>(std::fwrite(data.constData(), 1, static_cast<size_t>(data.size()), stream));
    static_cast<void>(std::fflush(stream));
}

}  // namespace

int main(int argc, char* argv[])
{
    QCoreApplication::setApplicationName(zapret::kApplicationName);
    QCoreApplication::setApplicationVersion(zapret::kApplicationVersion);
    QCoreApplication::setOrganizationName(QStringLiteral("Medvedeff"));

    QString parse_error;
    const QStringList arguments = [&argc, &argv]() {
        QStringList values;
        for (int index = 0; index < argc; ++index) {
            values.append(QString::fromLocal8Bit(argv[index]));
        }
        return values;
    }();
    const zapret::CommandLineOptions options = zapret::parseCommandLine(arguments, &parse_error);

    if (options.help_) {
        printUtf8(stdout, zapret::usageText());
        return 0;
    }
    if (options.version_) {
        printUtf8(stdout, zapret::kApplicationName + QLatin1Char(' ')
                              + zapret::kApplicationVersion + QLatin1Char('\n'));
        return 0;
    }
    if (!parse_error.isEmpty()) {
        printUtf8(stderr, QStringLiteral("error: ") + parse_error + QStringLiteral("\n\n")
                              + zapret::usageText());
        return 2;
    }

    if (options.internal_helper_) {
        QCoreApplication application(argc, argv);
        return zapret::runInternalHelper(application);
    }

    if (options.headless_) {
        QCoreApplication application(argc, argv);
        return zapret::runHeadless(options, application);
    }

#ifdef ZAPRETGUI_HAS_GUI
    // Running the GUI as root (needed for adaptive search) has no session
    // D-Bus, so the GNOME platform theme logs two harmless warnings on every
    // start. Keep the log readable without disabling all Qt diagnostics.
    QByteArray logging_rules = qgetenv("QT_LOGGING_RULES");
    if (!logging_rules.isEmpty()) {
        logging_rules.append(';');
    }
    logging_rules.append("qt.qpa.theme.dbus=false;qt.qpa.theme.gnome=false");
    qputenv("QT_LOGGING_RULES", logging_rules);

    QApplication application(argc, argv);
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QPalette palette;
    palette.setColor(QPalette::Window, QColor(QStringLiteral("#1e1f22")));
    palette.setColor(QPalette::WindowText, QColor(QStringLiteral("#e6e6e6")));
    palette.setColor(QPalette::Base, QColor(QStringLiteral("#2b2d31")));
    palette.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#313338")));
    palette.setColor(QPalette::Text, QColor(QStringLiteral("#e6e6e6")));
    palette.setColor(QPalette::Button, QColor(QStringLiteral("#313338")));
    palette.setColor(QPalette::ButtonText, QColor(QStringLiteral("#e6e6e6")));
    palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#5865f2")));
    palette.setColor(QPalette::HighlightedText, Qt::white);
    application.setPalette(palette);

    QString error;
    const auto paths = zapret::RuntimePaths::discover(options.app_dir_, options.state_dir_, &error);
    if (!paths.has_value()) {
        printUtf8(stderr, QStringLiteral("error: ") + error + QLatin1Char('\n'));
        return 2;
    }
    zapret::ui::MainWindow window(*paths, options.log_file_);
    window.show();
    if (options.telegram_dialog_) {
        window.openTelegramDialog();
    }
    return application.exec();
#else
    printUtf8(stderr, QStringLiteral("error: GUI не собран. Используйте --headless.\n"));
    return 2;
#endif
}
