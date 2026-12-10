#include "core/paths.hpp"

#include "core/process.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace zapret {

namespace {

QString canonical(const QString& path)
{
    const QFileInfo info(path);
    return info.exists() ? info.canonicalFilePath() : QDir::cleanPath(info.absoluteFilePath());
}

struct RuntimeLayout final {
    QString project_root{};
    QString resource_root{};
};

std::optional<RuntimeLayout> findLayout(const QString& candidate)
{
    const QString root = canonical(candidate);
    if (root.isEmpty()) {
        return std::nullopt;
    }
    if (QFileInfo::exists(root + QStringLiteral("/resources/core/linux"))) {
        return RuntimeLayout{root, root + QStringLiteral("/resources")};
    }
    if (QFileInfo::exists(root + QStringLiteral("/core/linux"))) {
        return RuntimeLayout{root, root};
    }
    if (QFileInfo::exists(root + QStringLiteral("/resources/core/bin/winws.exe"))) {
        return RuntimeLayout{root, root + QStringLiteral("/resources")};
    }
    if (QFileInfo::exists(root + QStringLiteral("/core/bin/winws.exe"))) {
        return RuntimeLayout{root, root};
    }
    return std::nullopt;
}

QString stateDirectory(const QString& requested)
{
    if (!requested.isEmpty()) {
        return canonical(requested);
    }
    const QString environment = qEnvironmentVariable("ZAPRET_GUI_STATE_DIR");
    if (!environment.isEmpty()) {
        return canonical(environment);
    }
#ifdef Q_OS_WIN
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return canonical(data + QStringLiteral("/zapret-gui"));
#else
    if (::geteuid() == 0) {
        // Do not hide root's adaptive profiles in /root: nfqws is commonly
        // dropped to the owner of resources/core and must still read them.
        return canonical(QStringLiteral("/var/lib/zapret-gui"));
    }
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return canonical(data + QStringLiteral("/zapret-gui"));
#endif
}

}  // namespace

std::optional<RuntimePaths> RuntimePaths::discover(const QString& app_dir,
                                                   const QString& state_dir,
                                                   QString* error)
{
    QStringList candidates;
    auto add_candidate = [&candidates](const QString& value) {
        if (!value.isEmpty() && !candidates.contains(value)) {
            candidates.append(value);
        }
    };

    add_candidate(app_dir);
    add_candidate(qEnvironmentVariable("ZAPRET_GUI_ROOT"));
    add_candidate(QCoreApplication::applicationDirPath());
    add_candidate(QDir::currentPath());
    for (const QString& data_dir :
         QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation)) {
        add_candidate(data_dir + QStringLiteral("/zapret-gui"));
    }

    std::optional<RuntimeLayout> layout;
    for (const QString& candidate : std::as_const(candidates)) {
        const QString base = canonical(candidate);
        const QStringList probes{
            base,
            base + QStringLiteral("/.."),
            base + QStringLiteral("/../.."),
        };
        for (const QString& probe : probes) {
            layout = findLayout(probe);
            if (layout.has_value()) {
                break;
            }
        }
        if (layout.has_value()) {
            break;
        }
    }

    if (!layout.has_value()) {
        if (error != nullptr) {
            *error = QStringLiteral(
                "Не найден каталог resources/core с профилями. Укажите --app-dir "
                "или ZAPRET_GUI_ROOT.");
        }
        return std::nullopt;
    }

    RuntimePaths paths;
    paths.project_root_ = layout->project_root;
    paths.resource_root_ = layout->resource_root;
    paths.core_dir_ = paths.resource_root_ + QStringLiteral("/core");
    paths.bin_dir_ = paths.core_dir_ + QStringLiteral("/bin");
    paths.lists_dir_ = paths.core_dir_ + QStringLiteral("/lists");
    paths.linux_dir_ = paths.core_dir_ + QStringLiteral("/linux");
#ifdef Q_OS_WIN
    paths.profiles_dir_ = paths.core_dir_;
    const QString bundled_engine = paths.bin_dir_ + QStringLiteral("/winws.exe");
    paths.nfqws_ = QFileInfo(bundled_engine).isFile()
                       ? bundled_engine
                       : findSystemExecutable(QStringLiteral("winws"));
#else
    paths.profiles_dir_ = paths.linux_dir_ + QStringLiteral("/profiles");
    const QString bundled_nfqws = paths.linux_dir_ + QStringLiteral("/nfqws");
    if (QFileInfo(bundled_nfqws).isExecutable()) {
        paths.nfqws_ = bundled_nfqws;
    } else {
        paths.nfqws_ = findSystemExecutable(QStringLiteral("nfqws"));
    }
#endif

    const bool explicit_state = !state_dir.isEmpty()
                                || !qEnvironmentVariable("ZAPRET_GUI_STATE_DIR").isEmpty();
    paths.state_dir_ = stateDirectory(state_dir);
    if (!explicit_state) {
        QDir probe;
        if (!probe.mkpath(paths.state_dir_)) {
            // Read-only home (containers, hardened servers) or an unwritable
            // XDG directory: fall back to the portable project-local folder.
            const QString fallback = paths.project_root_ + QStringLiteral("/user");
            if (probe.mkpath(fallback)) {
                paths.state_dir_ = fallback;
            }
        }
    }
    paths.adaptive_dir_ = paths.state_dir_ + QStringLiteral("/adaptive-strategies");
    paths.report_file_ = paths.state_dir_ + QStringLiteral("/adaptive-search-last.json");
    paths.settings_file_ = paths.state_dir_ + QStringLiteral("/settings.ini");

    if (paths.nfqws_.isEmpty() && error != nullptr) {
        *error = QStringLiteral(
            "Не найден движок обхода (nfqws/winws). Проверьте resources/core.");
    }
    return paths;
}

QString RuntimePaths::payload(const QString& file_name) const
{
    return bin_dir_ + QLatin1Char('/') + file_name;
}

QString RuntimePaths::listFile(const QString& file_name) const
{
    return lists_dir_ + QLatin1Char('/') + file_name;
}

QStringList RuntimePaths::missingAdaptiveComponents() const
{
    QStringList required{
        nfqws_,
        payload(QStringLiteral("tls_clienthello_www_google_com.bin")),
        payload(QStringLiteral("tls_clienthello_max_ru.bin")),
        payload(QStringLiteral("tls_clienthello_4pda_to.bin")),
        payload(QStringLiteral("quic_initial_www_google_com.bin")),
        payload(QStringLiteral("quic_initial_dbankcloud_ru.bin")),
        payload(QStringLiteral("stun.bin")),
        listFile(QStringLiteral("list-general.txt")),
        listFile(QStringLiteral("list-exclude.txt")),
        listFile(QStringLiteral("ipset-all.txt")),
        listFile(QStringLiteral("ipset-exclude.txt")),
        listFile(QStringLiteral("list-google.txt")),
    };
#ifdef Q_OS_WIN
    required.append(payload(QStringLiteral("WinDivert.dll")));
    required.append(payload(QStringLiteral("WinDivert64.sys")));
    required.append(payload(QStringLiteral("cygwin1.dll")));
#endif
    QStringList missing;
    for (const QString& path : required) {
        if (path.isEmpty() || !QFileInfo(path).isFile()) {
            missing.append(path.isEmpty() ? QStringLiteral("<nfqws>") : path);
        }
    }
    return missing;
}

QStringList RuntimePaths::missingSharedLibraries() const
{
    QStringList missing;
#ifdef Q_OS_WIN
    return missing;
#else
    if (nfqws_.isEmpty()) {
        return missing;
    }
    const ProcessResult ldd = runProcess(QStringLiteral("ldd"), {nfqws_}, {}, 10000,
                                         QProcessEnvironment{}, true);
    for (const QString& line : QString::fromUtf8(ldd.stdout_).split(QLatin1Char('\n'))) {
        if (line.contains(QStringLiteral("not found"))) {
            missing.append(line.trimmed());
        }
    }
    return missing;
#endif
}

bool RuntimePaths::ensureStateDirectories(QString* error) const
{
    QDir dir;
    const QStringList required{
        state_dir_,
        adaptive_dir_,
    };
    for (const QString& path : required) {
        if (!path.isEmpty() && !dir.mkpath(path)) {
            if (error != nullptr) {
                *error = QStringLiteral("Не удалось создать каталог: ") + path;
            }
            return false;
        }
        if (!path.isEmpty()) {
            // nfqws may run as a different uid after --uid=...; state and
            // hostlist directories must remain traversable.
            static_cast<void>(QFile::setPermissions(
                path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                          | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                          | QFileDevice::ExeGroup | QFileDevice::ReadOther
                          | QFileDevice::ExeOther));
        }
    }
    return true;
}

bool RuntimePaths::isRoot()
{
#ifdef Q_OS_WIN
    BOOL is_member = FALSE;
    PSID administrators = nullptr;
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    if (!::AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                    DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                    &administrators)) {
        return false;
    }
    const BOOL checked = ::CheckTokenMembership(nullptr, administrators, &is_member);
    ::FreeSid(administrators);
    return checked != FALSE && is_member != FALSE;
#else
    return ::geteuid() == 0;
#endif
}

QString RuntimePaths::findSystemExecutable(const QString& name)
{
    return QStandardPaths::findExecutable(name);
}

}  // namespace zapret
