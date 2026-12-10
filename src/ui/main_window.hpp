#pragma once

#include "core/paths.hpp"
#include "core/profile.hpp"
#include "core/runner.hpp"
#ifdef ZAPRETGUI_HAS_TELEGRAM
#include "telegram/mtproto_proxy.hpp"
#endif

#include <QFile>
#include <QMainWindow>
#include <QVector>

#include <memory>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QThread;
class QTimer;

namespace zapret::ui {

class AdaptiveWorker;
#ifdef ZAPRETGUI_HAS_TELEGRAM
class TelegramDialog;
#endif

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(RuntimePaths paths, QString log_file = {}, QWidget* parent = nullptr);
    ~MainWindow() override;

    void openTelegramDialog();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void buildInterface();
    void refreshProfiles();
    void startCurrentProfile();
    void startProfile(const Profile& profile);
    void stopProfile();
    void startAutotune();
    void startAutotuneWithMode(bool deep_search, bool offer_fallback);
    void cancelAutotune();
    void restoreTelegramProxy();
    void setBusy(bool busy);
    void appendLog(const QString& message);
    void scheduleSaveSettings();
    void saveSettings();
    void restoreSettings();
    [[nodiscard]] const Profile* currentProfile() const;

    RuntimePaths paths_{};
    ProfileRepository repository_;
    QVector<Profile> profiles_{};
    std::unique_ptr<NfqwsRunner> runner_{};
#ifdef ZAPRETGUI_HAS_TELEGRAM
    std::unique_ptr<telegram::MtprotoProxy> telegram_proxy_{};
    TelegramDialog* telegram_dialog_{nullptr};
#endif
    QThread* adaptive_thread_{nullptr};
    AdaptiveWorker* adaptive_worker_{nullptr};

    QComboBox* profile_combo_{nullptr};
    QLineEdit* targets_edit_{nullptr};
    QSpinBox* timeout_spin_{nullptr};
    QCheckBox* quic_check_{nullptr};
    QCheckBox* fallback_check_{nullptr};
    QCheckBox* apply_check_{nullptr};
    QPushButton* start_button_{nullptr};
    QPushButton* stop_button_{nullptr};
    QPushButton* autotune_button_{nullptr};
    QPushButton* cancel_button_{nullptr};
#ifdef ZAPRETGUI_HAS_TELEGRAM
    QPushButton* telegram_button_{nullptr};
#endif
    QProgressBar* progress_bar_{nullptr};
    QPlainTextEdit* log_view_{nullptr};
    QLabel* status_label_{nullptr};
    QTimer* monitor_timer_{nullptr};
    QTimer* settings_save_timer_{nullptr};
    QFile ui_log_file_{};
    QString last_profile_id_{};
    QString fallback_previous_profile_{};
    bool profile_active_{false};
    bool autotune_active_{false};
};

}  // namespace zapret::ui
