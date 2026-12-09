#pragma once

#include "telegram/mtproto_proxy.hpp"

#include <QDialog>
#include <QString>

class QCheckBox;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTimer;

namespace zapret::ui {

class TelegramDialog final : public QDialog {
    Q_OBJECT

public:
    TelegramDialog(telegram::MtprotoProxy* proxy,
                   QString settings_file,
                   QWidget* parent = nullptr);
    ~TelegramDialog() override;

    [[nodiscard]] bool isProxyRunning() const;

private:
    void buildInterface();
    void restoreSettings();
    void saveSettings();
    void startProxy();
    void stopProxy();
    void regenerateSecret();
    void copyLink();
    void openTelegram();
    void updateUi();
    void pollProxyLog();
    [[nodiscard]] QString currentLink() const;
    [[nodiscard]] QByteArray currentSecret() const;

    telegram::MtprotoProxy* proxy_{nullptr};
    QString settings_file_{};
    QTimer* poll_timer_{nullptr};
    QLineEdit* host_edit_{nullptr};
    QSpinBox* port_spin_{nullptr};
    QLineEdit* secret_edit_{nullptr};
    QLineEdit* link_edit_{nullptr};
    QCheckBox* auto_open_check_{nullptr};
    QPushButton* start_button_{nullptr};
    QPushButton* stop_button_{nullptr};
    QPlainTextEdit* log_view_{nullptr};
};

}  // namespace zapret::ui
