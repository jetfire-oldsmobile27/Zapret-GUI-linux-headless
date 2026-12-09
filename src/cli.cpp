#include "cli.hpp"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>

namespace zapret {

namespace {

bool takeValue(const QStringList& arguments, int* index, QString* value, QString* error)
{
    if (*index + 1 >= arguments.size()) {
        if (error != nullptr) {
            *error = QStringLiteral("Для параметра %1 нужно значение.").arg(arguments.at(*index));
        }
        return false;
    }
    *value = arguments.at(++(*index));
    return true;
}

}  // namespace

CommandLineOptions parseCommandLine(const QStringList& arguments, QString* error)
{
    CommandLineOptions options;
    for (int index = 1; index < arguments.size(); ++index) {
        const QString argument = arguments.at(index);
        QString value;
        auto split_value = [&](const QString& prefix) -> QString {
            return argument.startsWith(prefix) ? argument.mid(prefix.size()) : QString();
        };

        if (argument == QStringLiteral("--headless")) {
            options.headless_ = true;
        } else if (argument == QStringLiteral("--internal-helper")) {
            options.internal_helper_ = true;
            options.headless_ = true;
        } else if (argument == QStringLiteral("--list-profiles")
                   || argument == QStringLiteral("--list")) {
            options.list_profiles_ = true;
        } else if (argument == QStringLiteral("--check")) {
            options.check_ = true;
        } else if (argument == QStringLiteral("--status")) {
            options.status_ = true;
        } else if (argument == QStringLiteral("--autotune")) {
            options.autotune_ = true;
        } else if (argument == QStringLiteral("--apply")) {
            options.apply_ = true;
        } else if (argument == QStringLiteral("--include-quic")) {
            options.include_quic_ = true;
        } else if (argument == QStringLiteral("--deep")) {
            options.deep_search_ = true;
        } else if (argument == QStringLiteral("--json")) {
            options.json_ = true;
        } else if (argument == QStringLiteral("--version")) {
            options.version_ = true;
        } else if (argument == QStringLiteral("--help") || argument == QStringLiteral("-h")) {
            options.help_ = true;
        } else if (argument == QStringLiteral("--telegram-proxy")) {
            options.telegram_proxy_ = true;
            options.headless_ = true;
        } else if (argument == QStringLiteral("--telegram-dialog")) {
            options.telegram_dialog_ = true;
        } else if (argument == QStringLiteral("--telegram-host")
                   || argument.startsWith(QStringLiteral("--telegram-host="))) {
            value = split_value(QStringLiteral("--telegram-host="));
            if (value.isEmpty() && !takeValue(arguments, &index, &value, error)) {
                return {};
            }
            options.telegram_host_ = value;
        } else if (argument == QStringLiteral("--telegram-port")
                   || argument.startsWith(QStringLiteral("--telegram-port="))) {
            value = split_value(QStringLiteral("--telegram-port="));
            if (value.isEmpty() && !takeValue(arguments, &index, &value, error)) {
                return {};
            }
            bool ok = false;
            const int port = value.toInt(&ok);
            if (!ok || port < 1 || port > 65535) {
                if (error != nullptr) {
                    *error = QStringLiteral("Некорректный --telegram-port.");
                }
                return {};
            }
            options.telegram_port_ = port;
        } else if (argument == QStringLiteral("--telegram-secret")
                   || argument.startsWith(QStringLiteral("--telegram-secret="))) {
            value = split_value(QStringLiteral("--telegram-secret="));
            if (value.isEmpty() && !takeValue(arguments, &index, &value, error)) {
                return {};
            }
            options.telegram_secret_ = value;
        } else if (argument == QStringLiteral("--quiet") || argument == QStringLiteral("-q")) {
            options.quiet_ = true;
        } else if (argument == QStringLiteral("--verbose") || argument == QStringLiteral("-v")) {
            options.verbose_ = true;
        } else if (argument == QStringLiteral("--profile")
                   || argument.startsWith(QStringLiteral("--profile="))) {
            value = split_value(QStringLiteral("--profile="));
            if (value.isEmpty() && !takeValue(arguments, &index, &value, error)) {
                return {};
            }
            options.profile_ = value;
        } else if (argument == QStringLiteral("--print-profile")
                   || argument.startsWith(QStringLiteral("--print-profile="))) {
            value = split_value(QStringLiteral("--print-profile="));
            if (value.isEmpty() && !takeValue(arguments, &index, &value, error)) {
                return {};
            }
            options.print_profile_ = value;
        } else if (argument == QStringLiteral("--target")
                   || argument.startsWith(QStringLiteral("--target="))) {
            value = split_value(QStringLiteral("--target="));
            if (value.isEmpty() && !takeValue(arguments, &index, &value, error)) {
                return {};
            }
            options.targets_.append(value);
        } else if (argument == QStringLiteral("--timeout")
                   || argument.startsWith(QStringLiteral("--timeout="))) {
            value = split_value(QStringLiteral("--timeout="));
            if (value.isEmpty() && !takeValue(arguments, &index, &value, error)) {
                return {};
            }
            bool ok = false;
            const double timeout = value.toDouble(&ok);
            if (!ok || timeout < 1.0 || timeout > 120.0) {
                if (error != nullptr) {
                    *error = QStringLiteral("Некорректный --timeout (1..120 секунд).");
                }
                return {};
            }
            options.timeout_seconds_ = timeout;
        } else if (argument == QStringLiteral("--name")
                   || argument.startsWith(QStringLiteral("--name="))) {
            value = split_value(QStringLiteral("--name="));
            if (value.isEmpty() && !takeValue(arguments, &index, &value, error)) {
                return {};
            }
            options.name_ = value;
        } else if (argument == QStringLiteral("--app-dir")
                   || argument.startsWith(QStringLiteral("--app-dir="))) {
            value = split_value(QStringLiteral("--app-dir="));
            if (value.isEmpty() && !takeValue(arguments, &index, &value, error)) {
                return {};
            }
            options.app_dir_ = value;
        } else if (argument == QStringLiteral("--state-dir")
                   || argument.startsWith(QStringLiteral("--state-dir="))) {
            value = split_value(QStringLiteral("--state-dir="));
            if (value.isEmpty() && !takeValue(arguments, &index, &value, error)) {
                return {};
            }
            options.state_dir_ = value;
        } else if (argument == QStringLiteral("--log-file")
                   || argument.startsWith(QStringLiteral("--log-file="))) {
            value = split_value(QStringLiteral("--log-file="));
            if (value.isEmpty() && !takeValue(arguments, &index, &value, error)) {
                return {};
            }
            options.log_file_ = value;
        } else {
            if (error != nullptr) {
                *error = QStringLiteral("Неизвестный параметр: ") + argument;
            }
            return {};
        }
    }

    if (options.telegram_proxy_ || options.autotune_ || options.apply_
        || options.list_profiles_ || options.check_ || options.status_
        || !options.print_profile_.isEmpty() || options.version_ || options.help_) {
        options.headless_ = true;
    }
    return options;
}

QString usageText()
{
    return QStringLiteral(
        "Zapret GUI (C++/Qt, Linux + nfqws)\n"
        "\n"
        "Использование:\n"
        "  zapret-gui                         запустить минимальный графический интерфейс\n"
        "  zapret-gui --headless --profile general\n"
        "  zapret-gui --headless --autotune [--apply] [--target URL ...]\n"
        "  zapret-gui --list-profiles [--json]\n"
        "  zapret-gui --check\n"
        "  zapret-gui --status\n"
        "\n"
        "Параметры:\n"
        "  --headless              не создавать QApplication и не запускать UI\n"
        "  --profile NAME          запустить профиль (general, ALT, ALT2, ...)\n"
        "  --print-profile NAME    вывести параметры профиля в JSON и выйти\n"
        "  --autotune              выполнить адаптивный автоподбор параметров\n"
        "  --apply                 с --autotune сразу запустить найденный профиль\n"
        "  --target URL[,URL]      цели автоподбора (по умолчанию YouTube + Discord)\n"
        "  --include-quic          включить проверку HTTP/3/QUIC\n"
        "  --deep                  дополнительный перебор вариантов при неудаче\n"
        "  --timeout SECONDS       таймаут одной проверки (по умолчанию 5)\n"
        "  --name NAME             имя сохраняемого adaptive-профиля\n"
        "  --app-dir PATH          каталог с resources/core/linux\n"
        "  --state-dir PATH        каталог пользовательских профилей и отчётов\n"
        "  --log-file PATH         дублировать журнал в файл\n"
        "  --list-profiles         показать доступные профили\n"
        "  --check                 проверить компоненты runtime\n"
        "  --status                проверить запущен ли nfqws\n"
        "  --telegram-proxy        запустить локальный MTProto-прокси для Telegram\n"
        "  --telegram-dialog       открыть окно Telegram MTProto при запуске GUI\n"
        "  --telegram-host HOST    адрес прослушивания (по умолчанию 127.0.0.1)\n"
        "  --telegram-port PORT    порт MTProto-прокси (по умолчанию 1443)\n"
        "  --telegram-secret HEX   32 hex-символа secret (иначе сгенерируется)\n"
        "  --json                  машиночитаемый вывод там, где он поддерживается\n"
        "  --quiet, --verbose      уровень журнала\n"
        "  --version               вывести версию\n"
        "  --help                  показать эту справку\n"
        "\n"
        "NFQUEUE/nftables требуют root. Без root используется pkexec (Polkit).\n");
}

}  // namespace zapret
