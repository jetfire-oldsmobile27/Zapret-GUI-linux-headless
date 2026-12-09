#pragma once

#include <QString>
#include <QStringList>

#include <optional>

namespace zapret {

class RuntimePaths final {
public:
    RuntimePaths() = default;

    [[nodiscard]] static std::optional<RuntimePaths> discover(const QString& app_dir,
                                                              const QString& state_dir,
                                                              QString* error = nullptr);

    [[nodiscard]] bool valid() const { return !project_root_.isEmpty() && !nfqws_.isEmpty(); }
    [[nodiscard]] const QString& projectRoot() const { return project_root_; }
    [[nodiscard]] const QString& resourceRoot() const { return resource_root_; }
    [[nodiscard]] const QString& coreDir() const { return core_dir_; }
    [[nodiscard]] const QString& binDir() const { return bin_dir_; }
    [[nodiscard]] const QString& listsDir() const { return lists_dir_; }
    [[nodiscard]] const QString& linuxDir() const { return linux_dir_; }
    [[nodiscard]] const QString& profilesDir() const { return profiles_dir_; }
    [[nodiscard]] const QString& nfqws() const { return nfqws_; }
    [[nodiscard]] const QString& stateDir() const { return state_dir_; }
    [[nodiscard]] const QString& adaptiveDir() const { return adaptive_dir_; }
    [[nodiscard]] const QString& reportFile() const { return report_file_; }
    [[nodiscard]] const QString& settingsFile() const { return settings_file_; }
    [[nodiscard]] QString pidFile() const { return QStringLiteral("/run/zapret-gui-nfqws.pid"); }

    [[nodiscard]] QString payload(const QString& file_name) const;
    [[nodiscard]] QString listFile(const QString& file_name) const;
    [[nodiscard]] QStringList missingAdaptiveComponents() const;
    [[nodiscard]] QStringList missingSharedLibraries() const;
    [[nodiscard]] bool ensureStateDirectories(QString* error = nullptr) const;

    [[nodiscard]] static bool isRoot();
    [[nodiscard]] static QString findSystemExecutable(const QString& name);

private:
    QString project_root_{};
    QString resource_root_{};
    QString core_dir_{};
    QString bin_dir_{};
    QString lists_dir_{};
    QString linux_dir_{};
    QString profiles_dir_{};
    QString nfqws_{};
    QString state_dir_{};
    QString adaptive_dir_{};
    QString report_file_{};
    QString settings_file_{};
};

}  // namespace zapret
