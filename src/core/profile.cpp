#include "core/profile.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace zapret {

namespace {

QStringList splitPorts(const QString& value)
{
    QStringList ports;
    const QStringList parts = value.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        const QString trimmed = part.trimmed();
        if (!trimmed.isEmpty()) {
            ports.append(trimmed);
        }
    }
    return ports;
}

QString expandVariables(const QString& input, const RuntimePaths& paths)
{
    const QString game_tcp = qEnvironmentVariable("ZAPRET_GAME_FILTER_TCP",
                                                  QStringLiteral("12"));
    const QString game_udp = qEnvironmentVariable("ZAPRET_GAME_FILTER_UDP",
                                                  QStringLiteral("12"));
    QString value = input;
    value.replace(QStringLiteral("${LISTS_DIR}"), paths.listsDir());
    value.replace(QStringLiteral("$LISTS_DIR"), paths.listsDir());
    value.replace(QStringLiteral("${BIN_DIR}"), paths.binDir());
    value.replace(QStringLiteral("$BIN_DIR"), paths.binDir());
    value.replace(QStringLiteral("${GAME_FILTER_TCP}"), game_tcp);
    value.replace(QStringLiteral("${GAME_FILTER_UDP}"), game_udp);
    value.replace(QStringLiteral("%GameFilterTCP%"), game_tcp);
    value.replace(QStringLiteral("%GameFilterUDP%"), game_udp);
    value.replace(QStringLiteral("%LISTS%"), paths.listsDir() + QLatin1Char('/'));
    value.replace(QStringLiteral("%BIN%"), paths.binDir() + QLatin1Char('/'));
    value.replace(QStringLiteral("%~dp0bin\\"), paths.binDir() + QLatin1Char('/'));
    value.replace(QLatin1Char('\\'), QLatin1Char('/'));
    return value;
}

QString baseNameForId(const QString& path)
{
    QFileInfo info(path);
    QString name = info.completeBaseName();
    if (name.isEmpty()) {
        name = info.fileName();
    }
    return name;
}

int matchScore(const QString& id, const QString& display, const QString& query)
{
    const QString canonical_id = ProfileRepository::canonicalId(id);
    const QString canonical_display = ProfileRepository::canonicalId(display);
    const QString canonical_query = ProfileRepository::canonicalId(query);
    const QString stripped_id = canonical_id;
    const QString stripped_query = canonical_query;

    int score = -1;
    if (id.compare(query, Qt::CaseInsensitive) == 0) {
        score = 120;
    } else if (display.compare(query, Qt::CaseInsensitive) == 0) {
        score = 110;
    } else if (!canonical_query.isEmpty() && canonical_id == canonical_query) {
        score = 100;
    } else if (!canonical_query.isEmpty() && canonical_display == canonical_query) {
        score = 90;
    } else if (!stripped_query.isEmpty() && stripped_id == stripped_query) {
        score = 80;
    } else if (!stripped_query.isEmpty()
               && ProfileRepository::canonicalId(display).startsWith(stripped_query)) {
        score = 40;
    }

    if (!canonical_query.isEmpty()) {
        if (canonical_display.endsWith(QLatin1Char('_') + canonical_query)) {
            score = std::max(score, 70);
        } else if (canonical_display.contains(QLatin1Char('_') + canonical_query
                                              + QLatin1Char('_'))) {
            score = std::max(score, 65);
        } else if (canonical_display.contains(canonical_query)) {
            score = std::max(score, 50);
        }
    }

    // "ALT" is the traditional shorthand for the first alternative profile.
    if (canonical_query == QStringLiteral("alt")
        && (canonical_display.contains(QStringLiteral("_alt"))
            || canonical_display.contains(QStringLiteral("alt")))) {
        score = std::max(score, 60);
    }
    return score;
}

}  // namespace

LaunchSpec Profile::toLaunchSpec() const
{
    LaunchSpec spec;
    spec.name_ = name_.isEmpty() ? id_ : name_;
    spec.tcp_ports_ = tcp_ports_;
    spec.udp_ports_ = udp_ports_;
    spec.arguments_ = arguments_;
    return spec;
}

QJsonObject Profile::toJson() const
{
    QJsonObject object;
    object.insert(QStringLiteral("id"), id_);
    object.insert(QStringLiteral("name"), name_);
    object.insert(QStringLiteral("source"), source_path_);
    object.insert(QStringLiteral("generated"), generated_);
    object.insert(QStringLiteral("tcp_ports"), QJsonArray::fromStringList(tcp_ports_));
    object.insert(QStringLiteral("udp_ports"), QJsonArray::fromStringList(udp_ports_));
    object.insert(QStringLiteral("arguments"), QJsonArray::fromStringList(arguments_));
    return object;
}

QStringList splitShellWords(const QString& text)
{
    QString normalized = text;
    normalized.replace(QStringLiteral("\\\r\n"), QStringLiteral(" "));
    normalized.replace(QStringLiteral("\\\n"), QStringLiteral(" "));

    QStringList words;
    QString current;
    bool in_word = false;
    bool single_quote = false;
    bool double_quote = false;
    bool comment = false;

    for (int index = 0; index < normalized.size(); ++index) {
        const QChar character = normalized.at(index);
        if (comment) {
            if (character == QLatin1Char('\n')) {
                comment = false;
            }
            continue;
        }
        if (!single_quote && !double_quote && character == QLatin1Char('#') && !in_word) {
            comment = true;
            continue;
        }
        if (single_quote) {
            if (character == QLatin1Char('\'')) {
                single_quote = false;
            } else {
                current.append(character);
            }
            continue;
        }
        if (double_quote) {
            if (character == QLatin1Char('"')) {
                double_quote = false;
            } else if (character == QLatin1Char('\\') && index + 1 < normalized.size()
                       && (normalized.at(index + 1) == QLatin1Char('"')
                           || normalized.at(index + 1) == QLatin1Char('\\')
                           || normalized.at(index + 1) == QLatin1Char('$'))) {
                current.append(normalized.at(++index));
            } else {
                current.append(character);
            }
            continue;
        }
        if (character == QLatin1Char('\\') && index + 1 < normalized.size()) {
            current.append(normalized.at(++index));
            in_word = true;
            continue;
        }
        if (character == QLatin1Char('\'')) {
            single_quote = true;
            in_word = true;
            continue;
        }
        if (character == QLatin1Char('"')) {
            double_quote = true;
            in_word = true;
            continue;
        }
        if (character.isSpace()) {
            if (in_word) {
                words.append(current);
                current.clear();
                in_word = false;
            }
            continue;
        }
        current.append(character);
        in_word = true;
    }
    if (in_word) {
        words.append(current);
    }
    return words;
}

std::optional<Profile> parseProfileText(const QString& text,
                                        const QString& id,
                                        const QString& source_path,
                                        const RuntimePaths& paths,
                                        QString* error)
{
    const QStringList tokens = splitShellWords(text);
    int index = -1;
    for (int position = 0; position < tokens.size(); ++position) {
        if (tokens.at(position) == QStringLiteral("run_profile")) {
            index = position;
        }
    }
    if (index < 0 || index + 3 >= tokens.size()) {
        if (error != nullptr) {
            *error = QStringLiteral("В профиле не найден вызов run_profile.");
        }
        return std::nullopt;
    }

    Profile profile;
    profile.id_ = id;
    profile.source_path_ = source_path;
    profile.name_ = expandVariables(tokens.at(index + 1), paths);
    if (profile.name_.isEmpty()) {
        profile.name_ = id;
    }
    const QString tcp = expandVariables(tokens.at(index + 2), paths);
    const QString udp = expandVariables(tokens.at(index + 3), paths);
    profile.tcp_ports_ = splitPorts(tcp);
    profile.udp_ports_ = splitPorts(udp);
    for (int position = index + 4; position < tokens.size(); ++position) {
        const QString argument = expandVariables(tokens.at(position), paths);
        if (!argument.isEmpty()) {
            profile.arguments_.append(argument);
        }
    }
    if (profile.arguments_.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("Профиль не содержит аргументов nfqws.");
        }
        return std::nullopt;
    }
    return profile;
}

ProfileRepository::ProfileRepository(RuntimePaths paths)
    : paths_{std::move(paths)}
{
}

QVector<Profile> ProfileRepository::loadAll(QStringList* warnings) const
{
    QVector<Profile> profiles;
    QStringList errors;

    const QDir profiles_dir{paths_.profilesDir()};
    if (profiles_dir.exists()) {
        QStringList filters{QStringLiteral("*.sh"), QStringLiteral("*.bat")};
        const QStringList files = profiles_dir.entryList(filters, QDir::Files, QDir::Name);
        for (const QString& file : files) {
            const QString path = profiles_dir.filePath(file);
            std::optional<Profile> profile;
            QString error;
            if (file.endsWith(QStringLiteral(".sh"), Qt::CaseInsensitive)) {
                profile = loadShellProfile(path, &error);
            } else {
                profile = loadBatProfile(path, &error);
            }
            if (!profile.has_value()) {
                errors.append(QStringLiteral("%1: %2").arg(file, error));
                continue;
            }
            profiles.append(*profile);
        }
    }

    const QDir generated_dir{paths_.adaptiveDir()};
    if (generated_dir.exists()) {
        const QStringList files = generated_dir.entryList({QStringLiteral("*.json")}, QDir::Files,
                                                          QDir::Name);
        for (const QString& file : files) {
            QString error;
            const auto profile = loadGeneratedProfile(generated_dir.filePath(file), &error);
            if (!profile.has_value()) {
                errors.append(QStringLiteral("%1: %2").arg(file, error));
                continue;
            }
            profiles.append(*profile);
        }
    }

    std::sort(profiles.begin(), profiles.end(), [](const Profile& left, const Profile& right) {
        return QString::compare(left.id_, right.id_, Qt::CaseInsensitive) < 0;
    });
    if (warnings != nullptr) {
        *warnings = errors;
    }
    return profiles;
}

std::optional<Profile> ProfileRepository::find(const QVector<Profile>& profiles,
                                               const QString& query) const
{
    const Profile* best = nullptr;
    int best_score = -1;
    for (const Profile& profile : profiles) {
        const int score = matchScore(profile.id_, profile.name_, query);
        if (score > best_score) {
            best = &profile;
            best_score = score;
        }
    }
    if (best == nullptr || best_score < 0) {
        return std::nullopt;
    }
    return *best;
}

QString ProfileRepository::canonicalId(const QString& value)
{
    QString result = value.trimmed().toLower();
    if (result.endsWith(QStringLiteral(".sh"))) {
        result.chop(3);
    } else if (result.endsWith(QStringLiteral(".bat"))) {
        result.chop(4);
    } else if (result.endsWith(QStringLiteral(".json"))) {
        result.chop(5);
    }
    result.replace(QLatin1Char('('), QLatin1Char('_'));
    result.replace(QLatin1Char(')'), QLatin1Char('_'));
    result.replace(QLatin1Char('-'), QLatin1Char('_'));
    result.replace(QLatin1Char('.'), QLatin1Char('_'));
    result.replace(QLatin1Char(' '), QLatin1Char('_'));
    while (result.contains(QStringLiteral("__"))) {
        result.replace(QStringLiteral("__"), QStringLiteral("_"));
    }
    while (result.startsWith(QLatin1Char('_'))) {
        result.remove(0, 1);
    }
    while (result.endsWith(QLatin1Char('_'))) {
        result.chop(1);
    }
    return result;
}

std::optional<Profile> ProfileRepository::loadShellProfile(const QString& path,
                                                            QString* error) const
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error != nullptr) {
            *error = file.errorString();
        }
        return std::nullopt;
    }
    const QString text = QString::fromUtf8(file.readAll());
    return parseProfileText(text, baseNameForId(path), path, paths_, error);
}

std::optional<Profile> parseBatProfileText(const QString& raw_text,
                                           const QString& id,
                                           const QString& source_path,
                                           const RuntimePaths& paths,
                                           QString* error)
{
    QString text = raw_text;
    text.replace(QStringLiteral("^\r\n"), QStringLiteral(" "));
    text.replace(QStringLiteral("^\n"), QStringLiteral(" "));
    text.replace(QStringLiteral("^!"), QStringLiteral("!"));

    const int executable = text.indexOf(QStringLiteral("winws.exe"), 0, Qt::CaseInsensitive);
    if (executable < 0) {
        if (error != nullptr) {
            *error = QStringLiteral("Строка запуска winws.exe не найдена.");
        }
        return std::nullopt;
    }
    int arguments_start = executable + static_cast<int>(QStringLiteral("winws.exe").size());
    if (arguments_start < text.size() && text.at(arguments_start) == QLatin1Char('"')) {
        ++arguments_start;
    }
    const QString arguments_text = expandVariables(text.mid(arguments_start), paths);
    QStringList arguments = splitShellWords(arguments_text);
    if (!arguments.isEmpty() && !arguments.first().startsWith(QStringLiteral("--"))) {
        arguments.removeFirst();
    }

    Profile profile;
    profile.id_ = id;
    profile.name_ = profile.id_;
    profile.source_path_ = source_path;
    for (const QString& argument : std::as_const(arguments)) {
        if (argument.startsWith(QStringLiteral("--wf-tcp="))) {
            profile.tcp_ports_ = splitPorts(argument.mid(9));
        } else if (argument.startsWith(QStringLiteral("--wf-udp="))) {
            profile.udp_ports_ = splitPorts(argument.mid(9));
        } else {
            profile.arguments_.append(argument);
        }
    }
    if (profile.arguments_.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("Профиль не содержит аргументов nfqws.");
        }
        return std::nullopt;
    }
    if (profile.tcp_ports_.isEmpty() && profile.udp_ports_.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("Профиль не содержит --wf-tcp/--wf-udp.");
        }
        return std::nullopt;
    }
    return profile;
}

std::optional<Profile> ProfileRepository::loadBatProfile(const QString& path, QString* error) const
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error != nullptr) {
            *error = file.errorString();
        }
        return std::nullopt;
    }
    return parseBatProfileText(QString::fromUtf8(file.readAll()), baseNameForId(path), path,
                               paths_, error);
}

std::optional<Profile> ProfileRepository::loadGeneratedProfile(const QString& path,
                                                               QString* error) const
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error != nullptr) {
            *error = file.errorString();
        }
        return std::nullopt;
    }
    QJsonParseError parse_error{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
        if (error != nullptr) {
            *error = QStringLiteral("Некорректный JSON: ") + parse_error.errorString();
        }
        return std::nullopt;
    }
    const QJsonObject object = document.object();
    Profile profile;
    profile.id_ = object.value(QStringLiteral("id")).toString(baseNameForId(path));
    profile.name_ = object.value(QStringLiteral("name")).toString(profile.id_);
    profile.source_path_ = path;
    profile.generated_ = true;

    auto read_list = [](const QJsonValue& value) {
        QStringList result;
        if (value.isArray()) {
            for (const QJsonValue& item : value.toArray()) {
                result.append(item.toString());
            }
        } else if (value.isString()) {
            result = value.toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
        }
        return result;
    };
    profile.tcp_ports_ = read_list(object.value(QStringLiteral("tcp_ports")));
    profile.udp_ports_ = read_list(object.value(QStringLiteral("udp_ports")));
    profile.arguments_ = read_list(object.value(QStringLiteral("arguments")));
    if (profile.arguments_.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("В JSON-профиле нет аргументов nfqws.");
        }
        return std::nullopt;
    }
    return profile;
}

}  // namespace zapret
