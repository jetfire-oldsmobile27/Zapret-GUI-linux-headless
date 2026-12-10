#include "headless.hpp"

#include "core/adaptive_engine.hpp"
#include "core/log.hpp"
#include "core/paths.hpp"
#include "core/profile.hpp"
#include "core/runner.hpp"
#include "core/targets.hpp"
#ifdef ZAPRETGUI_HAS_TELEGRAM
#include "telegram/mtproto_proxy.hpp"
#endif
#include "version.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <cstdio>
#include <QTimer>

#include <csignal>
#ifndef Q_OS_WIN
#include <unistd.h>
#endif

namespace zapret {

namespace {

void printStdout(const QString& text)
{
    const QByteArray data = text.toUtf8();
    static_cast<void>(std::fwrite(data.constData(), 1, static_cast<size_t>(data.size()), stdout));
    static_cast<void>(std::fflush(stdout));
}

volatile std::sig_atomic_t g_headless_stop = 0;

void handleHeadlessSignal(int)
{
    g_headless_stop = 1;
}

QJsonObject statusJson()
{
    QJsonObject object;
#ifdef Q_OS_WIN
    object.insert(QStringLiteral("running"), false);
    object.insert(QStringLiteral("pid_file"), QString());
    return object;
#else
    const QString pid_file = QStringLiteral("/run/zapret-gui-nfqws.pid");
    QFile file(pid_file);
    if (!file.open(QIODevice::ReadOnly)) {
        object.insert(QStringLiteral("running"), false);
        return object;
    }
    const QStringList fields = QString::fromUtf8(file.readAll()).trimmed().split(
        QLatin1Char(' '), Qt::SkipEmptyParts);
    QJsonArray pids;
    bool running = false;
    for (const QString& field : fields) {
        bool ok = false;
        const qint64 pid = field.toLongLong(&ok);
        if (!ok || pid <= 0) {
            continue;
        }
        pids.append(pid);
        if (::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM) {
            running = true;
        }
    }
    object.insert(QStringLiteral("running"), running);
    object.insert(QStringLiteral("pids"), pids);
    object.insert(QStringLiteral("pid_file"), pid_file);
    return object;
#endif
}

int waitForRunner(NfqwsRunner& runner, const QString& profile_name, Logger& logger)
{
    QCoreApplication* application = QCoreApplication::instance();
    if (application == nullptr) {
        logger.error(QStringLiteral("Нет QCoreApplication для ожидания nfqws."));
        return 1;
    }

    std::signal(SIGINT, handleHeadlessSignal);
    std::signal(SIGTERM, handleHeadlessSignal);
#ifndef Q_OS_WIN
    std::signal(SIGHUP, handleHeadlessSignal);
#endif
    g_headless_stop = 0;

    QObject::connect(application, &QCoreApplication::aboutToQuit, application,
                     [&runner]() { runner.stop(); });
    QTimer stop_timer;
    QObject::connect(&stop_timer, &QTimer::timeout, application, [application]() {
        if (g_headless_stop != 0) {
            application->quit();
        }
    });
    stop_timer.start(200);

    bool unexpected_exit = false;
    QTimer health_timer;
    QObject::connect(&health_timer, &QTimer::timeout, application,
                     [application, &runner, &unexpected_exit, &logger]() {
                         if (g_headless_stop != 0) {
                             return;
                         }
                         if (!runner.running()) {
                             unexpected_exit = true;
                             logger.error(QStringLiteral(
                                 "nfqws или helper завершился неожиданно; правила "
                                 "nftables должны быть удалены helper-процессом."));
                             if (!runner.log().isEmpty()) {
                                 logger.error(runner.log());
                             }
                             application->quit();
                         }
                     });
    health_timer.start(500);

    logger.info(QStringLiteral("Профиль «%1» запущен. NFQUEUE активен, ожидаю SIGTERM.")
                    .arg(profile_name));
    const int event_loop_code = application->exec();
    health_timer.stop();
    stop_timer.stop();
    runner.stop();
    logger.info(QStringLiteral("Профиль «%1» остановлен.").arg(profile_name));
    return unexpected_exit ? 1 : event_loop_code;
}

int applyGeneratedProfile(const SearchOutcome& outcome,
                          const RuntimePaths& paths,
                          Logger& logger)
{
    if (outcome.output_profile_.isEmpty()) {
        logger.error(QStringLiteral("Автоподбор завершён, но профиль не сохранён."));
        return 4;
    }
    ProfileRepository repository(paths);
    const QVector<Profile> profiles = repository.loadAll();
    const auto profile = repository.find(
        profiles, QFileInfo(outcome.output_profile_).completeBaseName());
    if (!profile.has_value()) {
        logger.error(QStringLiteral("Сохранённый профиль не найден: ") + outcome.output_profile_);
        return 4;
    }
    NfqwsRunner runner(paths);
    QString error;
    if (!runner.start(profile->toLaunchSpec(), &error)) {
        logger.error(QStringLiteral("Не удалось запустить adaptive-профиль: ") + error);
        return 2;
    }
    return waitForRunner(runner, profile->name_, logger);
}

QVector<Profile> loadProfiles(const ProfileRepository& repository, Logger& logger)
{
    QStringList warnings;
    const QVector<Profile> profiles = repository.loadAll(&warnings);
    for (const QString& warning : warnings) {
        logger.warn(warning);
    }
    return profiles;
}

#ifdef ZAPRETGUI_HAS_TELEGRAM
int runTelegramProxy(const CommandLineOptions& options, Logger& logger)
{
    QCoreApplication* application = QCoreApplication::instance();
    if (application == nullptr) {
        logger.error(QStringLiteral("Нет QCoreApplication для Telegram proxy."));
        return 1;
    }

    telegram::TelegramProxyOptions proxy_options;
    proxy_options.host_ = options.telegram_host_;
    proxy_options.port_ = static_cast<quint16>(options.telegram_port_);
    proxy_options.auto_open_ = false;
    proxy_options.secret_ = telegram::MtprotoProxy::secretFromHex(options.telegram_secret_);
    if (proxy_options.secret_.size() != 16) {
        if (!options.telegram_secret_.isEmpty()) {
            logger.error(QStringLiteral("--telegram-secret должен быть 32 hex-символа."));
            return 2;
        }
        proxy_options.secret_ = telegram::MtprotoProxy::generateSecret();
    }

    telegram::MtprotoProxy proxy;
    QString error;
    if (!proxy.start(proxy_options, &error)) {
        logger.error(QStringLiteral("Не удалось запустить Telegram MTProto: ") + error);
        return 2;
    }
    logger.raw(proxy.link());
    logger.info(QStringLiteral("Telegram MTProto слушает %1:%2")
                    .arg(proxy_options.host_)
                    .arg(proxy_options.port_));

    std::signal(SIGINT, handleHeadlessSignal);
    std::signal(SIGTERM, handleHeadlessSignal);
#ifndef Q_OS_WIN
    std::signal(SIGHUP, handleHeadlessSignal);
#endif
    g_headless_stop = 0;

    QTimer stop_timer;
    QObject::connect(&stop_timer, &QTimer::timeout, application, [application]() {
        if (g_headless_stop != 0) {
            application->quit();
        }
    });
    stop_timer.start(200);

    QTimer log_timer;
    QObject::connect(&log_timer, &QTimer::timeout, application, [&proxy, &logger]() {
        const QStringList lines = proxy.takeLog();
        for (const QString& line : lines) {
            logger.info(line);
        }
    });
    log_timer.start(500);

    const int code = application->exec();
    log_timer.stop();
    stop_timer.stop();
    proxy.stop();
    return code;
}
#endif

int runAutotune(const CommandLineOptions& options,
                const RuntimePaths& paths,
                Logger& logger)
{
    QVector<Target> targets;
    QString error;
    if (options.targets_.isEmpty()) {
        targets = targets::parseTargets(targets::defaultTargetUrls(),
                                         options.include_quic_, &error);
    } else {
        targets = targets::parseTargets(options.targets_, options.include_quic_, &error);
    }
    if (targets.isEmpty()) {
        logger.error(QStringLiteral("Цели автоподбора: ") + error);
        return 2;
    }

    AdaptiveOptions adaptive;
    adaptive.timeout_seconds_ = options.timeout_seconds_;
    adaptive.targets_ = targets;
    adaptive.include_quic_ = options.include_quic_;
    adaptive.deep_search_ = options.deep_search_;
    adaptive.profile_name_ = options.name_;
    adaptive.save_report_ = true;

    AdaptiveEngine engine(paths, adaptive, [&logger](double fraction, const QString& label) {
        logger.info(QStringLiteral("[%1%] %2")
                        .arg(static_cast<int>(fraction * 100.0), 3)
                        .arg(label));
    });
    const SearchOutcome outcome = engine.run();

    if (options.json_) {
        logger.raw(QString::fromUtf8(
            QJsonDocument(outcome.toJson()).toJson(QJsonDocument::Indented)));
    } else {
        logger.info(QStringLiteral("Результат: ") + (outcome.success_ ? QStringLiteral("успех")
                                                                     : QStringLiteral("неудача")));
        logger.info(outcome.message_);
        if (!outcome.confidence_.isEmpty()) {
            logger.info(QStringLiteral("Достоверность: ") + outcome.confidence_);
        }
        if (!outcome.output_profile_.isEmpty()) {
            logger.info(QStringLiteral("Профиль сохранён: ") + outcome.output_profile_);
        }
    }
    if (!outcome.success_) {
        return 3;
    }
    if (options.apply_) {
        return applyGeneratedProfile(outcome, paths, logger);
    }
    return 0;
}

}  // namespace

int runHeadless(const CommandLineOptions& options, QCoreApplication& application)
{
    if (options.help_) {
        printStdout(usageText());
        return 0;
    }
    if (options.version_) {
        printStdout(kApplicationName + QLatin1Char(' ') + kApplicationVersion + QLatin1Char('\n'));
        return 0;
    }

    QString discover_error;
    const auto discovered = RuntimePaths::discover(options.app_dir_, options.state_dir_,
                                                   &discover_error);
    Logger logger(options.quiet_, options.verbose_, options.log_file_);
    if (!discovered.has_value()) {
        logger.error(discover_error);
        return 2;
    }
    const RuntimePaths paths = *discovered;
    logger.debug(QStringLiteral("project=%1").arg(paths.projectRoot()));
    logger.debug(QStringLiteral("resource=%1").arg(paths.resourceRoot()));
    logger.debug(QStringLiteral("nfqws=%1").arg(paths.nfqws()));
    logger.debug(QStringLiteral("state=%1").arg(paths.stateDir()));

    ProfileRepository repository(paths);

    if (options.telegram_proxy_) {
#ifdef ZAPRETGUI_HAS_TELEGRAM
        return runTelegramProxy(options, logger);
#else
        logger.error(QStringLiteral(
            "Telegram MTProto proxy пока поддерживается только в Linux-сборке."));
        return 2;
#endif
    }

    if (options.check_) {
        const QStringList missing = paths.missingAdaptiveComponents();
        const QStringList missing_libraries = paths.missingSharedLibraries();
        const bool runtime_ok = missing.isEmpty() && missing_libraries.isEmpty();
        QJsonObject object;
        object.insert(QStringLiteral("runtime_ok"), runtime_ok);
        object.insert(QStringLiteral("project_root"), paths.projectRoot());
        object.insert(QStringLiteral("nfqws"), paths.nfqws());
        object.insert(QStringLiteral("state_dir"), paths.stateDir());
        object.insert(QStringLiteral("missing"), QJsonArray::fromStringList(missing));
        object.insert(QStringLiteral("missing_libraries"),
                      QJsonArray::fromStringList(missing_libraries));
        object.insert(QStringLiteral("root"), RuntimePaths::isRoot());
        object.insert(QStringLiteral("pkexec"),
                      RuntimePaths::findSystemExecutable(QStringLiteral("pkexec")));
        object.insert(QStringLiteral("curl"),
                      RuntimePaths::findSystemExecutable(QStringLiteral("curl")));
        object.insert(QStringLiteral("nft"),
                      RuntimePaths::findSystemExecutable(QStringLiteral("nft")));
        object.insert(QStringLiteral("ip"),
                      RuntimePaths::findSystemExecutable(QStringLiteral("ip")));
        if (options.json_) {
            logger.raw(QString::fromUtf8(
                QJsonDocument(object).toJson(QJsonDocument::Indented)));
        } else {
            logger.raw(QStringLiteral("runtime_ok=%1").arg(runtime_ok ? "true" : "false"));
            logger.raw(QStringLiteral("project_root=%1").arg(paths.projectRoot()));
            logger.raw(QStringLiteral("nfqws=%1").arg(paths.nfqws()));
            logger.raw(QStringLiteral("state_dir=%1").arg(paths.stateDir()));
            if (!missing.isEmpty()) {
                logger.raw(QStringLiteral("missing=%1").arg(missing.join(QLatin1Char(','))));
            }
            if (!missing_libraries.isEmpty()) {
                logger.raw(QStringLiteral("missing_libraries=%1")
                               .arg(missing_libraries.join(QStringLiteral(" | "))));
            }
        }
        return runtime_ok ? 0 : 1;
    }

    if (options.list_profiles_) {
        const QVector<Profile> profiles = loadProfiles(repository, logger);
        if (options.json_) {
            QJsonArray array;
            for (const Profile& profile : profiles) {
                array.append(profile.toJson());
            }
            logger.raw(QString::fromUtf8(
                QJsonDocument(array).toJson(QJsonDocument::Indented)));
        } else {
            for (const Profile& profile : profiles) {
                logger.raw(QStringLiteral("%1\t%2\t%3")
                               .arg(profile.id_, profile.name_, profile.source_path_));
            }
        }
        return 0;
    }

    if (!options.print_profile_.isEmpty()) {
        const QVector<Profile> profiles = loadProfiles(repository, logger);
        const auto profile = repository.find(profiles, options.print_profile_);
        if (!profile.has_value()) {
            logger.error(QStringLiteral("Профиль не найден: ") + options.print_profile_);
            return 2;
        }
        logger.raw(QString::fromUtf8(
            QJsonDocument(profile->toJson()).toJson(QJsonDocument::Indented)));
        return 0;
    }

    if (options.status_) {
        const QJsonObject object = statusJson();
        if (options.json_) {
            logger.raw(QString::fromUtf8(
                QJsonDocument(object).toJson(QJsonDocument::Indented)));
        } else {
            logger.raw(object.value(QStringLiteral("running")).toBool() ? QStringLiteral("running")
                                                                        : QStringLiteral("stopped"));
        }
        return 0;
    }

    if (options.autotune_) {
        if (!paths.ensureStateDirectories(&discover_error)) {
            logger.error(discover_error);
            return 2;
        }
        return runAutotune(options, paths, logger);
    }

    if (!options.profile_.isEmpty()) {
        const QVector<Profile> profiles = loadProfiles(repository, logger);
        const auto profile = repository.find(profiles, options.profile_);
        if (!profile.has_value()) {
            logger.error(QStringLiteral("Профиль не найден: ") + options.profile_
                         + QStringLiteral(". Используйте --list-profiles."));
            return 2;
        }
        if (!NfqwsRunner::privilegedLaunchAvailable()) {
            logger.error(NfqwsRunner(paths).requiredPrivilegeHint());
            return 2;
        }
        logger.info(QStringLiteral("Запуск профиля «%1» (%2)")
                        .arg(profile->name_, profile->id_));
        logger.debug(QStringLiteral("nfqws args: ") + profile->arguments_.join(QLatin1Char(' ')));
        NfqwsRunner runner(paths);
        QString error;
        if (!runner.start(profile->toLaunchSpec(), &error)) {
            logger.error(QStringLiteral("Не удалось запустить nfqws: ") + error);
            return 2;
        }
        return waitForRunner(runner, profile->name_, logger);
    }

    const QByteArray usage = usageText().toUtf8();
    static_cast<void>(std::fwrite(usage.constData(), 1, static_cast<size_t>(usage.size()), stderr));
    return 2;
}

}  // namespace zapret
