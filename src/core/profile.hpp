#pragma once

#include "core/paths.hpp"
#include "core/types.hpp"

#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

namespace zapret {

struct LaunchSpec final {
    QString name_{};
    QStringList tcp_ports_{};
    QStringList udp_ports_{};
    QStringList arguments_{};
};

struct Profile final {
    QString id_{};
    QString name_{};
    QString source_path_{};
    QStringList tcp_ports_{};
    QStringList udp_ports_{};
    QStringList arguments_{};
    bool generated_{false};

    [[nodiscard]] LaunchSpec toLaunchSpec() const;
    [[nodiscard]] QJsonObject toJson() const;
};

[[nodiscard]] QStringList splitShellWords(const QString& text);
[[nodiscard]] std::optional<Profile> parseProfileText(const QString& text,
                                                      const QString& id,
                                                      const QString& source_path,
                                                      const RuntimePaths& paths,
                                                      QString* error = nullptr);
[[nodiscard]] std::optional<Profile> parseBatProfileText(const QString& text,
                                                         const QString& id,
                                                         const QString& source_path,
                                                         const RuntimePaths& paths,
                                                         QString* error = nullptr);

class ProfileRepository final {
public:
    explicit ProfileRepository(RuntimePaths paths);

    [[nodiscard]] QVector<Profile> loadAll(QStringList* warnings = nullptr) const;
    [[nodiscard]] std::optional<Profile> find(const QVector<Profile>& profiles,
                                              const QString& query) const;
    [[nodiscard]] static QString canonicalId(const QString& value);

private:
    [[nodiscard]] std::optional<Profile> loadShellProfile(const QString& path,
                                                          QString* error) const;
    [[nodiscard]] std::optional<Profile> loadBatProfile(const QString& path,
                                                        QString* error) const;
    [[nodiscard]] std::optional<Profile> loadGeneratedProfile(const QString& path,
                                                              QString* error) const;

    RuntimePaths paths_{};
};

}  // namespace zapret
