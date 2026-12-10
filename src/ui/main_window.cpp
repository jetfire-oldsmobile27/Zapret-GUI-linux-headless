#include "ui/main_window.hpp"

#include "core/targets.hpp"
#include "ui/adaptive_worker.hpp"
#ifdef ZAPRETGUI_HAS_TELEGRAM
#include "ui/telegram_dialog.hpp"
#endif
#include "version.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

namespace zapret::ui {

namespace {

QString defaultTargetsText()
{
    return targets::defaultTargetUrls().join(QStringLiteral(", "));
}

QStringList normalizedTargets(const QString& text)
{
    QStringList result;
    for (const QString& part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QString trimmed = part.trimmed();
        if (!trimmed.isEmpty()) {
            result.append(trimmed);
        }
    }
    result.sort(Qt::CaseInsensitive);
    return result;
}

bool isLegacyDefaultTargets(const QString& text)
{
    // Before Telegram and Xbox were added, this was the built-in default.
    static const QString legacy_default = QStringLiteral(
        "https://www.youtube.com/generate_204, https://discord.com/api/v10/gateway");
    return normalizedTargets(text) == normalizedTargets(legacy_default);
}

constexpr int kUiSettingsVersion = 2;

}  // namespace

MainWindow::MainWindow(RuntimePaths paths, QString log_file, QWidget* parent)
    : QMainWindow{parent}
    , paths_{std::move(paths)}
    , repository_{paths_}
#ifdef ZAPRETGUI_HAS_TELEGRAM
    , telegram_proxy_{std::make_unique<telegram::MtprotoProxy>()}
#endif
{
    QString log_error;
    static_cast<void>(paths_.ensureStateDirectories(&log_error));
    if (log_file.isEmpty()) {
        log_file = paths_.stateDir() + QStringLiteral("/ui.log");
    }
    ui_log_file_.setFileName(log_file);
    static_cast<void>(ui_log_file_.open(QIODevice::WriteOnly | QIODevice::Append
                                        | QIODevice::Text));
    buildInterface();
    restoreSettings();
    refreshProfiles();
    restoreTelegramProxy();
    appendLog(QStringLiteral("Zapret GUI %1 (C++/Qt, nfqws)").arg(kApplicationVersion));
    appendLog(NfqwsRunner(paths_).requiredPrivilegeHint());
    if (ui_log_file_.isOpen()) {
        appendLog(QStringLiteral("Журнал UI: ") + ui_log_file_.fileName());
    } else {
        appendLog(QStringLiteral("Не удалось открыть журнал UI: ") + log_error);
    }
    // Startup can restore/migrate values without emitting a widget signal
    // (for example, a migrated target list equal to the initial widget text).
    scheduleSaveSettings();
}

MainWindow::~MainWindow()
{
#ifdef ZAPRETGUI_HAS_TELEGRAM
    if (telegram_dialog_ != nullptr) {
        delete telegram_dialog_;
        telegram_dialog_ = nullptr;
    }
#endif
    if (adaptive_worker_ != nullptr) {
        adaptive_worker_->cancel();
    }
    if (adaptive_thread_ != nullptr) {
        adaptive_thread_->quit();
        adaptive_thread_->wait(30000);
    }
    if (runner_) {
        runner_->stop();
    }
#ifdef ZAPRETGUI_HAS_TELEGRAM
    if (telegram_proxy_) {
        telegram_proxy_->stop();
    }
#endif
}

void MainWindow::buildInterface()
{
    setWindowTitle(QStringLiteral("Zapret GUI"));
    resize(900, 640);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(12);

    auto* title = new QLabel(QStringLiteral("Zapret GUI"), central);
    QFont title_font = title->font();
    title_font.setPointSize(title_font.pointSize() + 6);
    title_font.setBold(true);
    title->setFont(title_font);
    layout->addWidget(title);

    auto* subtitle = new QLabel(
        QStringLiteral("Минимальный интерфейс. Управление профилями nfqws и "
                       "адаптивный автоподбор параметров."),
        central);
    subtitle->setWordWrap(true);
    subtitle->setEnabled(false);
    layout->addWidget(subtitle);

    auto* profile_row = new QHBoxLayout();
    profile_row->addWidget(new QLabel(QStringLiteral("Профиль:"), central));
    profile_combo_ = new QComboBox(central);
    profile_combo_->setMinimumWidth(360);
    profile_row->addWidget(profile_combo_, 1);
    auto* reload_button = new QPushButton(QStringLiteral("Обновить"), central);
    profile_row->addWidget(reload_button);
    layout->addLayout(profile_row);

    auto* targets_label = new QLabel(QStringLiteral("Цели автоподбора:"), central);
    layout->addWidget(targets_label);
    targets_edit_ = new QLineEdit(defaultTargetsText(), central);
    targets_edit_->setToolTip(
        QStringLiteral("Домены или HTTPS URL через запятую. По умолчанию YouTube и Discord."));
    layout->addWidget(targets_edit_);

    auto* options_row = new QHBoxLayout();
    timeout_spin_ = new QSpinBox(central);
    timeout_spin_->setRange(1, 120);
    timeout_spin_->setValue(5);
    timeout_spin_->setSuffix(QStringLiteral(" с"));
    timeout_spin_->setToolTip(QStringLiteral("Таймаут одной проверки."));
    options_row->addWidget(new QLabel(QStringLiteral("Таймаут:"), central));
    options_row->addWidget(timeout_spin_);
    quic_check_ = new QCheckBox(QStringLiteral("Проверять QUIC/HTTP3"), central);
    options_row->addWidget(quic_check_);
    fallback_check_ = new QCheckBox(QStringLiteral("Предлагать fallback"), central);
    fallback_check_->setToolTip(
        QStringLiteral("После обычного поиска спросить, пробовать ли глубокий перебор "
                       "для адресов, где стратегия не найдена."));
    fallback_check_->setChecked(true);
    options_row->addWidget(fallback_check_);
    apply_check_ = new QCheckBox(QStringLiteral("Запустить после подбора"), central);
    apply_check_->setChecked(true);
    options_row->addWidget(apply_check_);
    options_row->addStretch(1);
    layout->addLayout(options_row);

    auto* buttons = new QHBoxLayout();
    start_button_ = new QPushButton(QStringLiteral("Запустить"), central);
    stop_button_ = new QPushButton(QStringLiteral("Остановить"), central);
    autotune_button_ = new QPushButton(QStringLiteral("Автоподбор"), central);
    cancel_button_ = new QPushButton(QStringLiteral("Отменить поиск"), central);
#ifdef ZAPRETGUI_HAS_TELEGRAM
    telegram_button_ = new QPushButton(QStringLiteral("Telegram MTProto"), central);
#endif
    stop_button_->setEnabled(false);
    cancel_button_->setEnabled(false);
    buttons->addWidget(start_button_);
    buttons->addWidget(stop_button_);
    buttons->addSpacing(20);
    buttons->addWidget(autotune_button_);
    buttons->addWidget(cancel_button_);
#ifdef ZAPRETGUI_HAS_TELEGRAM
    buttons->addSpacing(20);
    buttons->addWidget(telegram_button_);
#endif
    buttons->addStretch(1);
    layout->addLayout(buttons);

    progress_bar_ = new QProgressBar(central);
    progress_bar_->setRange(0, 1000);
    progress_bar_->setValue(0);
    layout->addWidget(progress_bar_);

    log_view_ = new QPlainTextEdit(central);
    log_view_->setReadOnly(true);
    log_view_->setMaximumBlockCount(2000);
    layout->addWidget(log_view_, 1);

    status_label_ = new QLabel(QStringLiteral("Остановлено"), central);
    layout->addWidget(status_label_);

    setCentralWidget(central);

    connect(reload_button, &QPushButton::clicked, this, [this]() { refreshProfiles(); });
    connect(start_button_, &QPushButton::clicked, this, [this]() { startCurrentProfile(); });
    connect(stop_button_, &QPushButton::clicked, this, [this]() { stopProfile(); });
    connect(autotune_button_, &QPushButton::clicked, this, [this]() { startAutotune(); });
    connect(cancel_button_, &QPushButton::clicked, this, [this]() { cancelAutotune(); });
#ifdef ZAPRETGUI_HAS_TELEGRAM
    connect(telegram_button_, &QPushButton::clicked, this, [this]() { openTelegramDialog(); });
#endif
    connect(profile_combo_, &QComboBox::currentIndexChanged, this, [this](int) {
        if (!autotune_active_) {
            start_button_->setEnabled(profile_combo_->currentIndex() >= 0);
        }
        scheduleSaveSettings();
    });
    connect(targets_edit_, &QLineEdit::textChanged, this, [this]() {
        scheduleSaveSettings();
    });
    connect(timeout_spin_, &QSpinBox::valueChanged, this, [this](int) {
        scheduleSaveSettings();
    });
    connect(quic_check_, &QCheckBox::toggled, this, [this](bool) {
        scheduleSaveSettings();
    });
    connect(fallback_check_, &QCheckBox::toggled, this, [this](bool) {
        scheduleSaveSettings();
    });
    connect(apply_check_, &QCheckBox::toggled, this, [this](bool) {
        scheduleSaveSettings();
    });

    monitor_timer_ = new QTimer(this);
    connect(monitor_timer_, &QTimer::timeout, this, [this]() {
        if (profile_active_ && runner_ && !runner_->running()) {
            profile_active_ = false;
            stop_button_->setEnabled(false);
            status_label_->setText(QStringLiteral("Остановлено"));
            appendLog(QStringLiteral("nfqws завершился."));
            if (!runner_->log().isEmpty()) {
                appendLog(runner_->log());
            }
        }
    });
    monitor_timer_->start(1000);

    settings_save_timer_ = new QTimer(this);
    settings_save_timer_->setSingleShot(true);
    settings_save_timer_->setInterval(400);
    connect(settings_save_timer_, &QTimer::timeout, this, [this]() { saveSettings(); });
}

void MainWindow::refreshProfiles()
{
    const QString current = profile_combo_->currentData().toString();
    const QString selected = !current.isEmpty() ? current : last_profile_id_;
    QStringList warnings;
    profiles_ = repository_.loadAll(&warnings);
    for (const QString& warning : warnings) {
        appendLog(QStringLiteral("Профиль пропущен: ") + warning);
    }
    profile_combo_->blockSignals(true);
    profile_combo_->clear();
    for (const Profile& profile : profiles_) {
        profile_combo_->addItem(QStringLiteral("%1  [%2]").arg(profile.name_, profile.id_),
                                profile.id_);
    }
    profile_combo_->blockSignals(false);

    int index = 0;
    if (!selected.isEmpty()) {
        const int found = profile_combo_->findData(selected);
        if (found >= 0) {
            index = found;
        }
    }
    if (!profiles_.isEmpty()) {
        profile_combo_->setCurrentIndex(index);
        last_profile_id_ = profile_combo_->currentData().toString();
        start_button_->setEnabled(true);
        appendLog(QStringLiteral("Активный профиль: ") + profile_combo_->currentText());
        appendLog(QStringLiteral("Цели автоподбора: ") + targets_edit_->text());
    } else {
        start_button_->setEnabled(false);
        appendLog(QStringLiteral("Профили не найдены в ") + paths_.profilesDir());
    }
}

const Profile* MainWindow::currentProfile() const
{
    const QString id = profile_combo_->currentData().toString();
    if (id.isEmpty()) {
        return nullptr;
    }
    for (const Profile& profile : profiles_) {
        if (profile.id_ == id) {
            return &profile;
        }
    }
    return nullptr;
}

void MainWindow::startCurrentProfile()
{
    const Profile* profile = currentProfile();
    if (profile == nullptr) {
        QMessageBox::warning(this, QStringLiteral("Профиль"), QStringLiteral("Выберите профиль."));
        return;
    }
    startProfile(*profile);
}

void MainWindow::startProfile(const Profile& profile)
{
    stopProfile();
    runner_ = std::make_unique<NfqwsRunner>(paths_);
    appendLog(QStringLiteral("Запуск профиля «%1»...").arg(profile.name_));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString error;
    const bool started = runner_->start(profile.toLaunchSpec(), &error);
    QApplication::restoreOverrideCursor();
    if (!started) {
        appendLog(QStringLiteral("Ошибка запуска: ") + error);
        status_label_->setText(QStringLiteral("Ошибка"));
        QMessageBox::critical(this, QStringLiteral("nfqws"),
                              QStringLiteral("Не удалось запустить профиль:\n") + error);
        return;
    }
    profile_active_ = true;
    stop_button_->setEnabled(true);
    status_label_->setText(QStringLiteral("Работает: %1").arg(profile.name_));
    appendLog(QStringLiteral("nfqws запущен: %1").arg(runner_->lastCommandLine()));
}

void MainWindow::stopProfile()
{
    if (!runner_) {
        return;
    }
    if (runner_->running()) {
        appendLog(QStringLiteral("Остановка nfqws..."));
    }
    runner_->stop();
    profile_active_ = false;
    stop_button_->setEnabled(false);
    status_label_->setText(QStringLiteral("Остановлено"));
}

void MainWindow::startAutotune()
{
    startAutotuneWithMode(false, fallback_check_->isChecked());
}

void MainWindow::startAutotuneWithMode(bool deep_search, bool offer_fallback)
{
    if (autotune_active_) {
        return;
    }
    if (offer_fallback) {
        fallback_previous_profile_.clear();
    }
    QString error;
    const QVector<Target> targets = targets::parseTargets(
        {targets_edit_->text()}, quic_check_->isChecked(), &error);
    if (targets.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Автоподбор"), error);
        return;
    }
    if (!paths_.ensureStateDirectories(&error)) {
        QMessageBox::critical(this, QStringLiteral("Автоподбор"), error);
        return;
    }

    AdaptiveOptions options;
    options.timeout_seconds_ = static_cast<double>(timeout_spin_->value());
    options.targets_ = targets;
    options.include_quic_ = quic_check_->isChecked();
    options.deep_search_ = deep_search;
    options.save_report_ = true;

    auto* thread = new QThread(this);
    auto* worker = new AdaptiveWorker(paths_, options);
    adaptive_thread_ = thread;
    adaptive_worker_ = worker;
    worker->moveToThread(thread);
    connect(thread, &QThread::started, worker, &AdaptiveWorker::run);
    connect(worker, &AdaptiveWorker::progress, this,
            [this](double fraction, const QString& label) {
                progress_bar_->setValue(static_cast<int>(fraction * 1000.0));
                status_label_->setText(label);
                appendLog(QStringLiteral("[%1%] %2")
                              .arg(static_cast<int>(fraction * 100.0))
                              .arg(label));
            });
    connect(worker, &AdaptiveWorker::finished, this,
            [this, thread, offer_fallback](bool success, const QString& message,
                                           const QString& profile_path, const QString& confidence,
                                           const QStringList& failed_profiles,
                                           const QStringList& failed_targets) {
                if (adaptive_thread_ != thread) {
                    return;
                }
                appendLog(message);
                if (!failed_profiles.isEmpty() && offer_fallback) {
                    const QStringList details = failed_targets.isEmpty()
                                                    ? failed_profiles
                                                    : failed_targets;
                    const QString question =
                        QStringLiteral("Не найдена стратегия для:\n\n%1\n\n"
                                       "Попробовать глубокий fallback для этих адресов?")
                            .arg(details.join(QLatin1Char('\n')));
                    const auto answer = QMessageBox::question(
                        this, QStringLiteral("Автоподбор: fallback"), question,
                        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
                    if (answer == QMessageBox::Yes) {
                        if (!profile_path.isEmpty()) {
                            fallback_previous_profile_ = profile_path;
                        }
                        appendLog(QStringLiteral("Запускаю глубокий fallback: ")
                                  + details.join(QStringLiteral(", ")));
                        setBusy(false);
                        thread->quit();
                        QTimer::singleShot(250, this, [this]() {
                            startAutotuneWithMode(true, false);
                        });
                        return;
                    }
                }
                if (success) {
                    appendLog(QStringLiteral("Автоподбор завершён успешно."));
                    if (!fallback_previous_profile_.isEmpty()
                        && profile_path != fallback_previous_profile_) {
                        const QFileInfo old_profile(fallback_previous_profile_);
                        const QString old_data_dir =
                            old_profile.absolutePath() + QLatin1Char('/')
                            + old_profile.completeBaseName() + QStringLiteral(".d");
                        if (QFile::remove(old_profile.absoluteFilePath())) {
                            appendLog(QStringLiteral("Удалён промежуточный профиль: ")
                                      + fallback_previous_profile_);
                        }
                        QDir(old_data_dir).removeRecursively();
                        fallback_previous_profile_.clear();
                    }
                    status_label_->setText(QStringLiteral("Поиск завершён: ") + confidence);
                    progress_bar_->setValue(1000);
                    if (!profile_path.isEmpty()) {
                        appendLog(QStringLiteral("Профиль сохранён: ") + profile_path);
                    }
                } else {
                    appendLog(QStringLiteral("Автоподбор завершён с ошибкой."));
                    status_label_->setText(QStringLiteral("Автоподбор не удался"));
                    fallback_previous_profile_.clear();
                }
                setBusy(false);
                thread->quit();
                if (!success) {
                    QMessageBox::warning(this, QStringLiteral("Автоподбор"), message);
                }
                if (success && apply_check_->isChecked() && !profile_path.isEmpty()) {
                    const QString query = QFileInfo(profile_path).completeBaseName();
                    MainWindow::refreshProfiles();
                    const int index = profile_combo_->findData(query);
                    if (index >= 0) {
                        profile_combo_->setCurrentIndex(index);
                        const Profile* profile = currentProfile();
                        if (profile != nullptr) {
                            startProfile(*profile);
                        }
                    }
                }
            });
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this, thread]() {
        if (adaptive_thread_ == thread) {
            adaptive_thread_ = nullptr;
            adaptive_worker_ = nullptr;
        }
        thread->deleteLater();
    });

    setBusy(true);
    progress_bar_->setValue(0);
    appendLog(QStringLiteral("Запуск адаптивного поиска..."));
    thread->start();
}

void MainWindow::cancelAutotune()
{
    if (adaptive_worker_ == nullptr) {
        return;
    }
    adaptive_worker_->cancel();
    cancel_button_->setEnabled(false);
    status_label_->setText(QStringLiteral("Отмена поиска..."));
    appendLog(QStringLiteral("Запрошена отмена автоподбора."));
}

void MainWindow::setBusy(bool busy)
{
    autotune_active_ = busy;
    profile_combo_->setEnabled(!busy);
    targets_edit_->setEnabled(!busy);
    timeout_spin_->setEnabled(!busy);
    quic_check_->setEnabled(!busy);
    fallback_check_->setEnabled(!busy);
    apply_check_->setEnabled(!busy);
    start_button_->setEnabled(!busy && profile_combo_->currentIndex() >= 0);
    stop_button_->setEnabled(!busy && profile_active_);
    autotune_button_->setEnabled(!busy);
    cancel_button_->setEnabled(busy);
}

void MainWindow::appendLog(const QString& message)
{
    if (message.trimmed().isEmpty()) {
        return;
    }
    const QString line = QStringLiteral("[%1] %2")
                             .arg(QDateTime::currentDateTime().toString(
                                      QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                                  message);
    log_view_->appendPlainText(line);
    QTextStream console(stderr);
    console << line << Qt::endl;
    if (ui_log_file_.isOpen()) {
        QTextStream file(&ui_log_file_);
        file << line << Qt::endl;
        file.flush();
    }
}

void MainWindow::scheduleSaveSettings()
{
    if (settings_save_timer_ != nullptr) {
        settings_save_timer_->start();
    }
}

void MainWindow::saveSettings()
{
    const QString current_profile = profile_combo_->currentData().toString();
    if (!current_profile.isEmpty()) {
        last_profile_id_ = current_profile;
    }
    QSettings settings(paths_.settingsFile(), QSettings::IniFormat);
    settings.setValue(QStringLiteral("ui/geometry"), saveGeometry());
    if (!last_profile_id_.isEmpty()) {
        settings.setValue(QStringLiteral("ui/profile"), last_profile_id_);
    }
    settings.setValue(QStringLiteral("ui/settings_version"), kUiSettingsVersion);
    settings.setValue(QStringLiteral("ui/targets"), targets_edit_->text());
    settings.setValue(QStringLiteral("ui/timeout"), timeout_spin_->value());
    settings.setValue(QStringLiteral("ui/quic"), quic_check_->isChecked());
    settings.setValue(QStringLiteral("ui/fallback_prompt"), fallback_check_->isChecked());
    settings.setValue(QStringLiteral("ui/apply"), apply_check_->isChecked());
    settings.sync();
}

void MainWindow::restoreSettings()
{
    QSettings settings(paths_.settingsFile(), QSettings::IniFormat);
    restoreGeometry(settings.value(QStringLiteral("ui/geometry")).toByteArray());
    last_profile_id_ = settings.value(QStringLiteral("ui/profile")).toString();
    const int settings_version =
        settings.value(QStringLiteral("ui/settings_version"), 0).toInt();
    // QSettings stores comma-separated INI values as a QStringList, so
    // QVariant::toString() is empty for the default target list. Accept both.
    const QVariant targets_value =
        settings.value(QStringLiteral("ui/targets"), defaultTargetsText());
    QString targets_text = targets_value.toString();
    if (targets_text.isEmpty()) {
        targets_text = targets_value.toStringList().join(QStringLiteral(", "));
    }
    if (targets_text.isEmpty()) {
        targets_text = defaultTargetsText();
    } else if (settings_version < kUiSettingsVersion
               && isLegacyDefaultTargets(targets_text)) {
        // Do not override custom URLs, only the old built-in default. The
        // user explicitly saved this value before Telegram/Xbox existed.
        targets_text = defaultTargetsText();
    }
    targets_edit_->setText(targets_text);
    timeout_spin_->setValue(settings.value(QStringLiteral("ui/timeout"), 5).toInt());
    quic_check_->setChecked(settings.value(QStringLiteral("ui/quic"), false).toBool());
    fallback_check_->setChecked(settings.value(QStringLiteral("ui/fallback_prompt"), true).toBool());
    apply_check_->setChecked(settings.value(QStringLiteral("ui/apply"), true).toBool());
}

void MainWindow::openTelegramDialog()
{
#ifdef ZAPRETGUI_HAS_TELEGRAM
    if (telegram_proxy_ == nullptr) {
        return;
    }
    if (telegram_dialog_ == nullptr) {
        telegram_dialog_ = new TelegramDialog(telegram_proxy_.get(), paths_.settingsFile(), this);
        telegram_dialog_->setAttribute(Qt::WA_DeleteOnClose);
        connect(telegram_dialog_, &QObject::destroyed, this, [this]() {
            telegram_dialog_ = nullptr;
        });
    }
    telegram_dialog_->show();
    telegram_dialog_->raise();
    telegram_dialog_->activateWindow();
#endif
}

void MainWindow::restoreTelegramProxy()
{
#ifdef ZAPRETGUI_HAS_TELEGRAM
    if (telegram_proxy_ == nullptr) {
        return;
    }
    QSettings settings(paths_.settingsFile(), QSettings::IniFormat);
    if (!settings.value(QStringLiteral("telegram/enabled"), false).toBool()) {
        return;
    }
    telegram::TelegramProxyOptions options;
    options.host_ = settings.value(QStringLiteral("telegram/host"),
                                   QStringLiteral("127.0.0.1")).toString();
    options.port_ = static_cast<quint16>(
        settings.value(QStringLiteral("telegram/port"), 1443).toInt());
    options.secret_ = telegram::MtprotoProxy::secretFromHex(
        settings.value(QStringLiteral("telegram/secret")).toString());
    options.auto_open_ = settings.value(QStringLiteral("telegram/auto_open"), true).toBool();
    if (options.secret_.size() != 16) {
        return;
    }
    QString error;
    if (!telegram_proxy_->start(options, &error)) {
        appendLog(QStringLiteral("Telegram MTProto не запущен: ") + error);
        return;
    }
    appendLog(QStringLiteral("Telegram MTProto восстановлен: ") + telegram_proxy_->link());
#endif
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (settings_save_timer_ != nullptr) {
        settings_save_timer_->stop();
    }
    saveSettings();
    if (adaptive_worker_ != nullptr) {
        adaptive_worker_->cancel();
    }
    if (adaptive_thread_ != nullptr) {
        adaptive_thread_->quit();
        adaptive_thread_->wait(30000);
    }
#ifdef ZAPRETGUI_HAS_TELEGRAM
    if (telegram_dialog_ != nullptr) {
        delete telegram_dialog_;
        telegram_dialog_ = nullptr;
    }
#endif
    stopProfile();
#ifdef ZAPRETGUI_HAS_TELEGRAM
    if (telegram_proxy_) {
        telegram_proxy_->stop();
    }
#endif
    event->accept();
}

}  // namespace zapret::ui
