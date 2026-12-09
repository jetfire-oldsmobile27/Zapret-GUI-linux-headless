#include "ui/telegram_dialog.hpp"

#include <QCheckBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace zapret::ui {

namespace {

QString defaultSecretHex()
{
    return telegram::MtprotoProxy::secretToHex(telegram::MtprotoProxy::generateSecret());
}

}  // namespace

TelegramDialog::TelegramDialog(telegram::MtprotoProxy* proxy,
                               QString settings_file,
                               QWidget* parent)
    : QDialog{parent}
    , proxy_{proxy}
    , settings_file_{std::move(settings_file)}
{
    setWindowTitle(QStringLiteral("Telegram MTProto"));
    setMinimumSize(620, 520);
    buildInterface();
    restoreSettings();
    updateUi();

    poll_timer_ = new QTimer(this);
    poll_timer_->setInterval(500);
    connect(poll_timer_, &QTimer::timeout, this, [this]() {
        pollProxyLog();
        updateUi();
    });
    poll_timer_->start();
}

TelegramDialog::~TelegramDialog()
{
    saveSettings();
}

bool TelegramDialog::isProxyRunning() const
{
    return proxy_ != nullptr && proxy_->isRunning();
}

void TelegramDialog::buildInterface()
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);

    auto* intro = new QLabel(
        QStringLiteral(
            "Локальный MTProto-прокси для Telegram Desktop. Секрет генерируется "
            "автоматически; откройте ссылку tg://proxy или скопируйте её вручную."),
        this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto* form = new QFormLayout();
    host_edit_ = new QLineEdit(this);
    host_edit_->setPlaceholderText(QStringLiteral("127.0.0.1"));
    form->addRow(QStringLiteral("Адрес прослушивания"), host_edit_);
    port_spin_ = new QSpinBox(this);
    port_spin_->setRange(1, 65535);
    port_spin_->setValue(1443);
    form->addRow(QStringLiteral("Порт"), port_spin_);
    auto* secret_row = new QHBoxLayout();
    secret_edit_ = new QLineEdit(this);
    secret_edit_->setMaxLength(32);
    secret_edit_->setPlaceholderText(QStringLiteral("32 hex-символа"));
    secret_row->addWidget(secret_edit_, 1);
    auto* new_secret = new QPushButton(QStringLiteral("Новый ключ"), this);
    secret_row->addWidget(new_secret);
    form->addRow(QStringLiteral("MTProto secret"), secret_row);
    layout->addLayout(form);

    auto* link_row = new QHBoxLayout();
    link_row->addWidget(new QLabel(QStringLiteral("Ссылка:"), this));
    link_edit_ = new QLineEdit(this);
    link_edit_->setReadOnly(true);
    link_row->addWidget(link_edit_, 1);
    auto* copy_button = new QPushButton(QStringLiteral("Копировать"), this);
    link_row->addWidget(copy_button);
    layout->addLayout(link_row);

    auto_open_check_ = new QCheckBox(
        QStringLiteral("Автоматически открывать Telegram после запуска"), this);
    layout->addWidget(auto_open_check_);

    auto* buttons = new QHBoxLayout();
    start_button_ = new QPushButton(QStringLiteral("Запустить прокси"), this);
    stop_button_ = new QPushButton(QStringLiteral("Остановить"), this);
    auto* open_button = new QPushButton(QStringLiteral("Открыть в Telegram"), this);
    buttons->addWidget(start_button_);
    buttons->addWidget(stop_button_);
    buttons->addWidget(open_button);
    buttons->addStretch(1);
    auto* close_button = new QPushButton(QStringLiteral("Закрыть"), this);
    buttons->addWidget(close_button);
    layout->addLayout(buttons);

    log_view_ = new QPlainTextEdit(this);
    log_view_->setReadOnly(true);
    log_view_->setMaximumBlockCount(500);
    layout->addWidget(log_view_, 1);

    connect(new_secret, &QPushButton::clicked, this, [this]() { regenerateSecret(); });
    connect(copy_button, &QPushButton::clicked, this, [this]() { copyLink(); });
    connect(open_button, &QPushButton::clicked, this, [this]() { openTelegram(); });
    connect(start_button_, &QPushButton::clicked, this, [this]() { startProxy(); });
    connect(stop_button_, &QPushButton::clicked, this, [this]() { stopProxy(); });
    connect(close_button, &QPushButton::clicked, this, &QDialog::close);
}

void TelegramDialog::restoreSettings()
{
    QSettings settings(settings_file_, QSettings::IniFormat);
    host_edit_->setText(settings.value(QStringLiteral("telegram/host"),
                                       QStringLiteral("127.0.0.1")).toString());
    port_spin_->setValue(settings.value(QStringLiteral("telegram/port"), 1443).toInt());
    const QString saved_secret = settings.value(QStringLiteral("telegram/secret")).toString();
    if (telegram::MtprotoProxy::secretFromHex(saved_secret).size() == 16) {
        secret_edit_->setText(saved_secret);
    } else {
        secret_edit_->setText(defaultSecretHex());
    }
    auto_open_check_->setChecked(settings.value(QStringLiteral("telegram/auto_open"), true).toBool());
    const bool enabled = settings.value(QStringLiteral("telegram/enabled"), false).toBool();
    if (enabled && proxy_ != nullptr && !proxy_->isRunning()) {
        startProxy();
    }
}

void TelegramDialog::saveSettings()
{
    QSettings settings(settings_file_, QSettings::IniFormat);
    settings.setValue(QStringLiteral("telegram/host"), host_edit_->text().trimmed());
    settings.setValue(QStringLiteral("telegram/port"), port_spin_->value());
    settings.setValue(QStringLiteral("telegram/secret"), secret_edit_->text().trimmed().toLower());
    settings.setValue(QStringLiteral("telegram/auto_open"), auto_open_check_->isChecked());
    settings.setValue(QStringLiteral("telegram/enabled"), isProxyRunning());
    settings.sync();
}

QByteArray TelegramDialog::currentSecret() const
{
    QByteArray secret = telegram::MtprotoProxy::secretFromHex(secret_edit_->text());
    if (secret.size() != 16) {
        secret = telegram::MtprotoProxy::generateSecret();
    }
    return secret;
}

QString TelegramDialog::currentLink() const
{
    QString host = host_edit_->text().trimmed();
    if (host.isEmpty()) {
        host = QStringLiteral("127.0.0.1");
    }
    if (host == QStringLiteral("0.0.0.0")) {
        host = QStringLiteral("127.0.0.1");
    } else if (host == QStringLiteral("::")) {
        host = QStringLiteral("::1");
    }
    return QStringLiteral("tg://proxy?server=%1&port=%2&secret=%3")
        .arg(host)
        .arg(port_spin_->value())
        .arg(telegram::MtprotoProxy::secretToHex(currentSecret()));
}

void TelegramDialog::startProxy()
{
    if (proxy_ == nullptr) {
        return;
    }
    QByteArray secret = currentSecret();
    if (telegram::MtprotoProxy::secretFromHex(secret_edit_->text()).size() != 16) {
        secret_edit_->setText(telegram::MtprotoProxy::secretToHex(secret));
    }
    telegram::TelegramProxyOptions options;
    options.host_ = host_edit_->text().trimmed();
    if (options.host_.isEmpty()) {
        options.host_ = QStringLiteral("127.0.0.1");
    }
    options.port_ = static_cast<quint16>(port_spin_->value());
    options.secret_ = secret;
    options.auto_open_ = auto_open_check_->isChecked();

    QString error;
    if (!proxy_->start(options, &error)) {
        QMessageBox::warning(this, QStringLiteral("Telegram MTProto"), error);
        log_view_->appendPlainText(QStringLiteral("Ошибка запуска: ") + error);
        updateUi();
        return;
    }
    log_view_->appendPlainText(QStringLiteral("Прокси запущен: ") + currentLink());
    saveSettings();
    updateUi();
    if (auto_open_check_->isChecked()) {
        QTimer::singleShot(600, this, [this]() { openTelegram(); });
    }
}

void TelegramDialog::stopProxy()
{
    if (proxy_ != nullptr) {
        proxy_->stop();
    }
    saveSettings();
    updateUi();
}

void TelegramDialog::regenerateSecret()
{
    secret_edit_->setText(defaultSecretHex());
    saveSettings();
}

void TelegramDialog::copyLink()
{
    QGuiApplication::clipboard()->setText(currentLink());
    log_view_->appendPlainText(QStringLiteral("Ссылка скопирована в буфер обмена."));
}

void TelegramDialog::openTelegram()
{
    const QString link = currentLink();
    const QStringList candidates{
        QStringLiteral("Telegram"),
        QStringLiteral("telegram-desktop"),
        QStringLiteral("telegram-desktop-beta"),
    };
    QString executable;
    for (const QString& candidate : candidates) {
        const QString found = QStandardPaths::findExecutable(candidate);
        if (!found.isEmpty()) {
            executable = found;
            break;
        }
    }
    if (!executable.isEmpty()) {
        if (QProcess::startDetached(executable, {})) {
            QTimer::singleShot(1400, this, [this, link]() {
                QDesktopServices::openUrl(QUrl(link));
            });
            log_view_->appendPlainText(QStringLiteral("Telegram Desktop запущен, открываю ссылку."));
            return;
        }
    }
    if (!QDesktopServices::openUrl(QUrl(link))) {
        QMessageBox::warning(
            this, QStringLiteral("Telegram MTProto"),
            QStringLiteral("Не удалось открыть ссылку. Скопируйте её вручную."));
    }
}

void TelegramDialog::updateUi()
{
    const bool running = isProxyRunning();
    start_button_->setEnabled(!running);
    stop_button_->setEnabled(running);
    host_edit_->setEnabled(!running);
    port_spin_->setEnabled(!running);
    secret_edit_->setEnabled(!running);
    link_edit_->setText(currentLink());
    setWindowTitle(running ? QStringLiteral("Telegram MTProto — запущен")
                           : QStringLiteral("Telegram MTProto"));
}

void TelegramDialog::pollProxyLog()
{
    if (proxy_ == nullptr) {
        return;
    }
    const QStringList lines = proxy_->takeLog();
    for (const QString& line : lines) {
        log_view_->appendPlainText(line);
    }
}

}  // namespace zapret::ui
