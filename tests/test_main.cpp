#include "cli.hpp"
#include "core/hostlist.hpp"
#include "core/paths.hpp"
#include "core/profile.hpp"
#include "core/strategy_catalog.hpp"
#include "core/targets.hpp"
#include "core/types.hpp"
#ifdef ZAPRETGUI_HAS_TELEGRAM
#include "telegram/mtproto_proxy.hpp"
#endif

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QSet>
#include <QStringList>
#include <QRandomGenerator>
#include <QtTest>

#include <algorithm>

using namespace zapret;

class TestZapret final : public QObject {
    Q_OBJECT

private slots:
    void shellWords();
    void profileParser();
    void batProfileParser();
    void repositoryLoadsProfiles();
    void repositoryFindsGeneralAndAlt();
    void catalogIsConsistent();
    void catalogRendersPayloadPaths();
    void targetExpansion();
    void hostlists();
    void generatedProfile();
    void commandLine();
    void outcomeJson();
#ifdef ZAPRETGUI_HAS_TELEGRAM
    void telegramProxy();
#endif
};

void TestZapret::shellWords()
{
    const QStringList words = splitShellWords(
        QStringLiteral("run_profile \"general\" \"80,443\" \"443\" \\\n"
                       "--hostlist=${LISTS_DIR}/list.txt --dpi-desync=fake,fakedsplit "
                       "--value=\"two words\""));
    QCOMPARE(words.value(0), QStringLiteral("run_profile"));
    QCOMPARE(words.value(1), QStringLiteral("general"));
    QCOMPARE(words.value(2), QStringLiteral("80,443"));
    QCOMPARE(words.value(3), QStringLiteral("443"));
    QCOMPARE(words.value(4), QStringLiteral("--hostlist=${LISTS_DIR}/list.txt"));
    QCOMPARE(words.value(6), QStringLiteral("--value=two words"));
}

void TestZapret::profileParser()
{
    const RuntimePaths paths = []() {
        const auto discovered = RuntimePaths::discover({}, {}, nullptr);
        return discovered.value_or(RuntimePaths{});
    }();
    if (!paths.valid()) {
        QSKIP("runtime assets are not available");
    }
    QString error;
    const auto profile = parseProfileText(
        QStringLiteral("run_profile \"general (ALT)\" \"80,443\" \"443\" \\\n"
                       "--filter-tcp=443 --hostlist=${LISTS_DIR}/list-general.txt "
                       "--new --dpi-desync=fake"),
        QStringLiteral("general (ALT)"), QStringLiteral("<test>"), paths, &error);
    QVERIFY2(profile.has_value(), qPrintable(error));
    QCOMPARE(profile->name_, QStringLiteral("general (ALT)"));
    QCOMPARE(profile->tcp_ports_, QStringList({QStringLiteral("80"), QStringLiteral("443")}));
    QCOMPARE(profile->udp_ports_, QStringList({QStringLiteral("443")}));
    QVERIFY(profile->arguments_.contains(
        QStringLiteral("--hostlist=") + paths.listsDir() + QStringLiteral("/list-general.txt")));
}

void TestZapret::batProfileParser()
{
    const auto discovered = RuntimePaths::discover({}, {}, nullptr);
    if (!discovered.has_value()) {
        QSKIP("runtime assets are not available");
    }
    const QString bat = QStringLiteral(
        "@echo off\n"
        "set \"BIN=%~dp0bin\\\"\n"
        "set \"LISTS=%~dp0lists\\\"\n"
        "start \"zapret\" /min \"%BIN%winws.exe\" \n"
        "  --wf-tcp=80,443,%GameFilterTCP% --wf-udp=443 ^\n"
        "  --filter-tcp=443 --hostlist=\"%LISTS%list-general.txt\" \n"
        "  --new --dpi-desync=fake\n");
    QString error;
    const auto profile = parseBatProfileText(bat, QStringLiteral("general"), QStringLiteral("<test>.bat"),
                                             *discovered, &error);
    QVERIFY2(profile.has_value(), qPrintable(error));
    QCOMPARE(profile->id_, QStringLiteral("general"));
    QCOMPARE(profile->tcp_ports_, QStringList({QStringLiteral("80"), QStringLiteral("443"),
                                               QStringLiteral("12")}));
    QCOMPARE(profile->udp_ports_, QStringList({QStringLiteral("443")}));
    QVERIFY(profile->arguments_.contains(QStringLiteral("--filter-tcp=443")));
    QVERIFY(profile->arguments_.contains(
        QStringLiteral("--hostlist=") + discovered->listsDir() + QStringLiteral("/list-general.txt")));

    const QDir core_dir(discovered->coreDir());
    const QStringList bat_files = core_dir.entryList({QStringLiteral("*.bat")}, QDir::Files,
                                                     QDir::Name);
    QVERIFY(!bat_files.isEmpty());
    for (const QString& file_name : bat_files) {
        QFile real_bat(core_dir.filePath(file_name));
        QVERIFY(real_bat.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString text = QString::fromUtf8(real_bat.readAll());
        if (!text.contains(QStringLiteral("winws.exe"))
            || (!text.contains(QStringLiteral("--wf-tcp="))
                && !text.contains(QStringLiteral("--wf-udp=")))) {
            continue;
        }
        const auto real_profile = parseBatProfileText(
            text, QFileInfo(real_bat).completeBaseName(), real_bat.fileName(),
            *discovered, &error);
        QVERIFY2(real_profile.has_value(),
                 qPrintable(file_name + QStringLiteral(": ") + error));
        QVERIFY2(!real_profile->tcp_ports_.isEmpty(), qPrintable(file_name));
        QVERIFY2(!real_profile->arguments_.isEmpty(), qPrintable(file_name));
    }
}

void TestZapret::repositoryLoadsProfiles()
{
    const auto discovered = RuntimePaths::discover({}, {}, nullptr);
    if (!discovered.has_value()) {
        QSKIP("runtime assets are not available");
    }
    ProfileRepository repository(*discovered);
    QStringList warnings;
    const QVector<Profile> profiles = repository.loadAll(&warnings);
    QVERIFY2(profiles.size() >= 10, qPrintable(warnings.join(QLatin1Char('\n'))));
    QSet<QString> ids;
    for (const Profile& profile : profiles) {
        QVERIFY(!profile.id_.isEmpty());
        QVERIFY(!profile.arguments_.isEmpty());
        QVERIFY(!profile.tcp_ports_.isEmpty() || !profile.udp_ports_.isEmpty());
        QVERIFY(!ids.contains(profile.id_));
        ids.insert(profile.id_);
    }
}

void TestZapret::repositoryFindsGeneralAndAlt()
{
    const auto discovered = RuntimePaths::discover({}, {}, nullptr);
    if (!discovered.has_value()) {
        QSKIP("runtime assets are not available");
    }
    ProfileRepository repository(*discovered);
    const QVector<Profile> profiles = repository.loadAll();
    const auto general = repository.find(profiles, QStringLiteral("general"));
    QVERIFY(general.has_value());
    QCOMPARE(general->id_, QStringLiteral("general"));
    const auto alt = repository.find(profiles, QStringLiteral("ALT"));
    QVERIFY(alt.has_value());
    QVERIFY(alt->name_.contains(QStringLiteral("ALT"), Qt::CaseInsensitive));
    const auto alt2 = repository.find(profiles, QStringLiteral("ALT2"));
    QVERIFY(alt2.has_value());
    QVERIFY(alt2->name_.contains(QStringLiteral("ALT2"), Qt::CaseInsensitive));
}

void TestZapret::catalogIsConsistent()
{
    QVERIFY(!catalog::tcpStrategies().isEmpty());
    QVERIFY(!catalog::quicStrategies().isEmpty());
    QSet<QString> ids;
    for (const Strategy& strategy : catalog::tcpStrategies()) {
        QVERIFY(!strategy.id_.isEmpty());
        QVERIFY(!strategy.options_.isEmpty());
        QVERIFY(!ids.contains(strategy.id_));
        ids.insert(strategy.id_);
        QCOMPARE(strategy.protocol_, Protocol::Https);
    }
    for (const Strategy& strategy : catalog::quicStrategies()) {
        QVERIFY(!ids.contains(strategy.id_));
        QCOMPARE(strategy.protocol_, Protocol::Quic);
    }
    const QVector<Strategy> youtube = catalog::strategiesFor(Protocol::Https,
                                                             QStringLiteral("youtube"));
    QVERIFY(!youtube.isEmpty());
    QCOMPARE(youtube.first().id_, QStringLiteral("disorder-midsld"));
}

void TestZapret::catalogRendersPayloadPaths()
{
    const auto discovered = RuntimePaths::discover({}, {}, nullptr);
    if (!discovered.has_value()) {
        QSKIP("runtime assets are not available");
    }
    StrategyPaths paths;
    paths.fake_tls_ = discovered->payload(QStringLiteral("tls_clienthello_www_google_com.bin"));
    paths.fake_quic_ = discovered->payload(QStringLiteral("quic_initial_www_google_com.bin"));
    const Strategy strategy = catalog::tcpStrategies().first();
    const QStringList options = renderStrategyOptions(strategy, paths);
    QVERIFY(!options.isEmpty());
    for (const QString& option : options) {
        QVERIFY2(!option.contains(QStringLiteral("{fake_tls}")), qPrintable(option));
        QVERIFY2(!option.contains(QStringLiteral("{fake_quic}")), qPrintable(option));
    }
}

void TestZapret::targetExpansion()
{
    QString error;
    const QVector<Target> youtube = targets::parseTargets(
        {QStringLiteral("https://www.youtube.com/generate_204")}, false, &error);
    QVERIFY2(!youtube.isEmpty(), qPrintable(error));
    QCOMPARE(youtube.first().service_, QStringLiteral("youtube"));

    const QVector<Target> discord = targets::parseTargets(
        {QStringLiteral("https://discord.com/app")}, false, &error);
    QVERIFY2(discord.size() >= 4, qPrintable(error));
    QVERIFY(std::any_of(discord.cbegin(), discord.cend(), [](const Target& target) {
        return target.validator_ == QStringLiteral("websocket");
    }));
    QVERIFY(std::any_of(discord.cbegin(), discord.cend(), [](const Target& target) {
        return target.profile_ == QStringLiteral("discord_update");
    }));

    const QVector<Target> telegram = targets::parseTargets(
        {QStringLiteral("https://t.me/")}, false, &error);
    QVERIFY2(telegram.size() >= 3, qPrintable(error));
    QVERIFY(std::any_of(telegram.cbegin(), telegram.cend(), [](const Target& target) {
        return target.profile_ == QStringLiteral("telegram")
               && target.validator_ == QStringLiteral("websocket");
    }));

    const QVector<Target> xbox = targets::parseTargets(
        {QStringLiteral("https://www.xbox.com/")}, false, &error);
    QVERIFY2(xbox.size() >= 2, qPrintable(error));
    QVERIFY(std::any_of(xbox.cbegin(), xbox.cend(), [](const Target& target) {
        return target.service_ == QStringLiteral("xbox")
               && target.hostname_.contains(QStringLiteral("xboxlive.com"));
    }));

    const QVector<Target> defaults = targets::defaultTargets();
    const QSet<QString> default_services = [&defaults]() {
        QSet<QString> services;
        for (const Target& target : defaults) {
            services.insert(target.service_);
        }
        return services;
    }();
    QVERIFY(default_services.contains(QStringLiteral("youtube")));
    QVERIFY(default_services.contains(QStringLiteral("discord")));
    QVERIFY(default_services.contains(QStringLiteral("telegram")));
    QVERIFY(default_services.contains(QStringLiteral("xbox")));

    const QVector<Target> custom = targets::parseTargets(
        {QStringLiteral("https://example.org/")}, false, &error);
    QCOMPARE(custom.size(), 1);
    QCOMPARE(custom.first().service_, QStringLiteral("custom"));

    QVERIFY(targets::parseTargets({QStringLiteral("http://example.org")}, false, &error).isEmpty());
}

void TestZapret::hostlists()
{
    QString error;
    const QVector<Target> youtube = targets::parseTargets(
        {QStringLiteral("https://www.youtube.com/generate_204")}, false, &error);
    const QStringList hosts = hostlist::profileHosts(QStringLiteral("youtube"), youtube);
    QVERIFY(hosts.contains(QStringLiteral("googlevideo.com")));
    QVERIFY(hosts.contains(QStringLiteral("youtube.com")));

    const QVector<Target> discord = targets::parseTargets(
        {QStringLiteral("https://discord.com/app")}, false, &error);
    const auto groups = hostlist::groupedTargets(discord);
    QVERIFY(groups.contains(QStringLiteral("discord_app")));
    QVERIFY(groups.contains(QStringLiteral("discord_update")));

    const QStringList app_hosts = hostlist::profileHosts(
        QStringLiteral("discord_app"), groups.value(QStringLiteral("discord_app")));
    QVERIFY(app_hosts.contains(QStringLiteral("^discord.com")));
    QVERIFY(app_hosts.contains(QStringLiteral("discord.media")));
    QVERIFY(!app_hosts.contains(QStringLiteral("updates.discord.com")));
    const QStringList update_hosts = hostlist::profileHosts(
        QStringLiteral("discord_update"), groups.value(QStringLiteral("discord_update")));
    QVERIFY(update_hosts.contains(QStringLiteral("updates.discord.com")));

    const QVector<Target> telegram = targets::parseTargets(
        {QStringLiteral("https://t.me/")}, false, &error);
    const auto telegram_groups = hostlist::groupedTargets(telegram);
    const QStringList telegram_hosts = hostlist::profileHosts(
        QStringLiteral("telegram"), telegram_groups.value(QStringLiteral("telegram")));
    QVERIFY(telegram_hosts.contains(QStringLiteral("web.telegram.org")));

    const QVector<Target> xbox = targets::parseTargets(
        {QStringLiteral("https://www.xbox.com/")}, false, &error);
    const auto xbox_groups = hostlist::groupedTargets(xbox);
    const QStringList xbox_hosts = hostlist::profileHosts(
        QStringLiteral("xbox"), xbox_groups.value(QStringLiteral("xbox")));
    QVERIFY(xbox_hosts.contains(QStringLiteral("xbox.com")));
    QVERIFY(xbox_hosts.contains(QStringLiteral("xboxlive.com")));
    QCOMPARE(hostlist::serviceForHost(QStringLiteral("assets1.xboxlive.com")),
             QStringLiteral("xbox"));
}

void TestZapret::generatedProfile()
{
    QTemporaryDir state;
    QVERIFY(state.isValid());
    const auto discovered = RuntimePaths::discover({}, state.path(), nullptr);
    if (!discovered.has_value()) {
        QSKIP("runtime assets are not available");
    }
    const RuntimePaths paths = *discovered;
    QVERIFY(QDir().mkpath(paths.adaptiveDir()));

    QJsonObject object;
    object.insert(QStringLiteral("id"), QStringLiteral("test-adaptive"));
    object.insert(QStringLiteral("name"), QStringLiteral("test-adaptive"));
    object.insert(QStringLiteral("tcp_ports"), QJsonArray::fromStringList({"80", "443"}));
    object.insert(QStringLiteral("udp_ports"), QJsonArray::fromStringList({"443"}));
    object.insert(QStringLiteral("arguments"),
                  QJsonArray::fromStringList({"--filter-tcp=443", "--dpi-desync=fake"}));
    QFile file(paths.adaptiveDir() + QStringLiteral("/test-adaptive.json"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(object).toJson());
    file.close();

    ProfileRepository repository(paths);
    const QVector<Profile> profiles = repository.loadAll();
    const auto profile = repository.find(profiles, QStringLiteral("test-adaptive"));
    QVERIFY(profile.has_value());
    QVERIFY(profile->generated_);
    QCOMPARE(profile->tcp_ports_, QStringList({QStringLiteral("80"), QStringLiteral("443")}));
    QCOMPARE(profile->udp_ports_, QStringList({QStringLiteral("443")}));
}

void TestZapret::commandLine()
{
    QString error;
    const CommandLineOptions options = parseCommandLine(
        {QStringLiteral("zapret-gui"), QStringLiteral("--headless"),
         QStringLiteral("--profile"), QStringLiteral("general"), QStringLiteral("--timeout=7.5"),
         QStringLiteral("--target=https://example.org"), QStringLiteral("--include-quic")},
        &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(options.headless_);
    QCOMPARE(options.profile_, QStringLiteral("general"));
    QCOMPARE(options.timeout_seconds_, 7.5);
    QVERIFY(options.include_quic_);
    QCOMPARE(options.targets_.size(), 1);

    error.clear();
    const CommandLineOptions invalid = parseCommandLine(
        {QStringLiteral("zapret-gui"), QStringLiteral("--timeout=0")}, &error);
    QVERIFY(!error.isEmpty());
    QVERIFY(invalid.profile_.isEmpty());
}

void TestZapret::outcomeJson()
{
    SearchOutcome outcome;
    outcome.success_ = true;
    outcome.message_ = QStringLiteral("ok");
    outcome.confidence_ = QStringLiteral("test");
    outcome.failed_profiles_ = {QStringLiteral("xbox")};
    const QJsonObject object = outcome.toJson();
    QCOMPARE(object.value(QStringLiteral("success")).toBool(), true);
    QCOMPARE(object.value(QStringLiteral("message")).toString(), QStringLiteral("ok"));
    QCOMPARE(object.value(QStringLiteral("failed_profiles")).toArray().size(), 1);
    QCOMPARE(object.value(QStringLiteral("failed_profiles")).toArray().first().toString(),
             QStringLiteral("xbox"));
}

#ifdef ZAPRETGUI_HAS_TELEGRAM
void TestZapret::telegramProxy()
{
    const QByteArray secret = telegram::MtprotoProxy::generateSecret();
    QCOMPARE(secret.size(), 16);
    const QString hex = telegram::MtprotoProxy::secretToHex(secret);
    QCOMPARE(hex.size(), 32);
    QCOMPARE(telegram::MtprotoProxy::secretFromHex(hex), secret);

    telegram::TelegramProxyOptions options;
    options.host_ = QStringLiteral("127.0.0.1");
    options.secret_ = secret;
    telegram::MtprotoProxy proxy;
    QString error;
    bool started = false;
    for (int attempt = 0; attempt < 5 && !started; ++attempt) {
        options.port_ = static_cast<quint16>(QRandomGenerator::global()->bounded(30000, 50000));
        started = proxy.start(options, &error);
    }
    QVERIFY2(started, qPrintable(error));
    QVERIFY(proxy.isRunning());
    QVERIFY(proxy.link().startsWith(QStringLiteral("tg://proxy?")));
    QVERIFY(proxy.link().contains(QStringLiteral("secret=") + hex));
    QVERIFY(!proxy.takeLog().isEmpty());
    proxy.stop();
    QVERIFY(!proxy.isRunning());
}
#endif

QTEST_GUILESS_MAIN(TestZapret)

#include "test_main.moc"
