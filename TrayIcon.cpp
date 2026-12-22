#include "TrayIcon.h"
#include "AppSettings.h"
#include "CaptureTool.h"
#include "SettingsDialog.h"
#include "ThemeManager.h"
#include "UiIcons.h"
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QHash>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QTimer>
#include <utility>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

TrayIcon::TrayIcon(QObject *parent) : QObject(parent)
{
    trayIcon = new QSystemTrayIcon(QIcon(QStringLiteral(":/icons/silo_logo.ico")), this);
    trayMenu = new QMenu;
    panelAction = trayMenu->addAction(QStringLiteral("打开历史记录"));
    connect(panelAction, &QAction::triggered, this, &TrayIcon::historyRequested);
    applicationsAction = trayMenu->addAction(QStringLiteral("打开应用"));
    connect(applicationsAction, &QAction::triggered, this, &TrayIcon::applicationsRequested);
    auto *capture = trayMenu->addMenu(QStringLiteral("截图"));
    regionAction = capture->addAction(QStringLiteral("区域截图"));
    auto *fullAction = capture->addAction(QStringLiteral("全屏截图"));
    connect(regionAction, &QAction::triggered, this, [this] { QTimer::singleShot(0, this, [this] { if (captureTool) captureTool->captureRegion(); }); });
    connect(fullAction, &QAction::triggered, this, [this] { QTimer::singleShot(0, this, [this] { if (captureTool) captureTool->captureFullScreen(); }); });
    trayMenu->addSeparator();
    pauseAction = trayMenu->addAction(QStringLiteral("暂停记录")); pauseAction->setCheckable(true);
    connect(pauseAction, &QAction::triggered, this, &TrayIcon::pauseRequested);
    auto *themes = trayMenu->addMenu(QStringLiteral("主题"));
    auto *group = new QActionGroup(this); group->setExclusive(true);
    for (const auto &pair : {qMakePair(QStringLiteral("跟随系统"), QStringLiteral("system")), qMakePair(QStringLiteral("浅色"), QStringLiteral("light")), qMakePair(QStringLiteral("深色"), QStringLiteral("dark"))}) {
        auto *action = themes->addAction(pair.first); action->setData(pair.second); action->setCheckable(true); group->addAction(action); themeActions << action;
        connect(action, &QAction::triggered, this, [this, action] {
            setThemeMode(action->data().toString());
        });
    }
    auto *settings = trayMenu->addAction(QStringLiteral("设置")); connect(settings, &QAction::triggered, this, [this] { openSettingsDialog(); });
    auto *about = trayMenu->addAction(QStringLiteral("关于")); connect(about, &QAction::triggered, this, [this] { openSettingsDialog(4); });
    trayMenu->addSeparator();
    auto *exit = trayMenu->addAction(QStringLiteral("退出")); exit->setObjectName("exitApplication"); connect(exit, &QAction::triggered, this, &TrayIcon::exitRequested);
    trayIcon->setContextMenu(trayMenu);
    connect(trayIcon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) emit trayLeftClicked();
    });
    connect(trayIcon, &QSystemTrayIcon::messageClicked, this, &TrayIcon::historyRequested);
    connect(trayMenu, &QMenu::aboutToShow, this, &TrayIcon::refresh);
    const auto config = AppSettings::createSettings();
    captureSequence = QKeySequence(config.value(AppSettings::kCaptureHotkey, AppSettings::kDefaultCaptureHotkey).toString()).toString(QKeySequence::PortableText);
    panelSequence = QKeySequence(config.value("shortcuts/panel", "Ctrl+Shift+V").toString()).toString(QKeySequence::PortableText);
    applicationsSequence = QKeySequence(config.value(AppSettings::kApplicationsHotkey).toString()).toString(QKeySequence::PortableText);
    captureId = ++nextId;
    if (!registerKey(QKeySequence(captureSequence), captureId)) captureId = 0;
    panelId = ++nextId;
    if (captureSequence == panelSequence || !registerKey(QKeySequence(panelSequence), panelId)) panelId = 0;
    if (!applicationsSequence.isEmpty()) {
        applicationsId = ++nextId;
        if (applicationsSequence == captureSequence || applicationsSequence == panelSequence
            || !registerKey(QKeySequence(applicationsSequence), applicationsId)) applicationsId = 0;
    }
    if (!captureId || !panelId || (!applicationsSequence.isEmpty() && !applicationsId))
        registrationError = QStringLiteral("部分快捷键无法使用，可能已被其他程序占用。截图：%1；历史：%2；应用：%3。仍可通过按钮或托盘操作。")
            .arg(captureId ? captureSequence : QStringLiteral("未启用"), panelId ? panelSequence : QStringLiteral("未启用"),
                 applicationsId ? applicationsSequence : applicationsSequence.isEmpty() ? QStringLiteral("未设置") : QStringLiteral("未启用"));
    qApp->installNativeEventFilter(this); refresh(); trayIcon->show();
}
TrayIcon::~TrayIcon() {
    qApp->removeNativeEventFilter(this); finishHotkeyUpdate(false); unregisterKey(captureId); unregisterKey(panelId); unregisterKey(applicationsId);
    if (settingsDialog) delete settingsDialog;
    delete trayMenu;
}
QString TrayIcon::applyHotkeys(const QString &capture, const QString &panel)
{
    const auto failure = prepareHotkeys(capture, panel, applicationsSequence);
    if (failure.isEmpty()) finishHotkeyUpdate(true);
    return failure;
}
QString TrayIcon::prepareHotkeys(const QString &capture, const QString &panel, const QString &applications)
{
    finishHotkeyUpdate(false);
    const QKeySequence captureKey(capture, QKeySequence::PortableText), panelKey(panel, QKeySequence::PortableText),
        applicationsKey(applications, QKeySequence::PortableText);
    if (captureKey.count() != 1 || panelKey.count() != 1 || (!applications.isEmpty() && applicationsKey.count() != 1))
        return QStringLiteral("请设置有效的截图和历史快捷键；应用快捷键可以留空。原快捷键仍然有效。");
    if (captureKey == panelKey || (!applicationsKey.isEmpty() && (applicationsKey == captureKey || applicationsKey == panelKey)))
        return QStringLiteral("截图、历史和应用的快捷键不能相同。原快捷键仍然有效。");
    HotkeyUpdate update;
    update.capture = captureKey.toString(QKeySequence::PortableText);
    update.panel = panelKey.toString(QKeySequence::PortableText);
    update.applications = applicationsKey.toString(QKeySequence::PortableText);
    QHash<QString, int> existing;
    if (captureId) existing[captureSequence] = captureId;
    if (panelId) existing[panelSequence] = panelId;
    if (applicationsId) existing[applicationsSequence] = applicationsId;
    auto acquire = [&](const QString &text) {
        if (text.isEmpty()) return 0;
        if (existing.contains(text)) return existing.value(text);
        const int id = ++nextId;
        if (!registerKey(QKeySequence(text, QKeySequence::PortableText), id)) return 0;
        update.acquired.insert(id); return id;
    };
    update.captureId = acquire(update.capture);
    update.panelId = update.captureId ? acquire(update.panel) : 0;
    if (update.captureId && update.panelId) update.applicationsId = acquire(update.applications);
    if (!update.captureId || !update.panelId || (!update.applications.isEmpty() && !update.applicationsId)) {
        for (int id : update.acquired) unregisterKey(id);
        return QStringLiteral("快捷键无法使用，可能已被其他程序占用，请换一组。原快捷键仍然有效。");
    }
    // Keep every old registration until the settings write has succeeded. This
    // also allows swapping shortcuts between roles without unregistering them.
    preparedHotkeys = std::move(update);
    return {};
}
void TrayIcon::finishHotkeyUpdate(bool commit)
{
    if (!preparedHotkeys) return;
    const auto update = std::move(*preparedHotkeys);
    preparedHotkeys.reset();
    if (!commit) {
        for (int id : update.acquired) unregisterKey(id);
        return;
    }
    for (int id : {captureId, panelId, applicationsId})
        if (id && id != update.captureId && id != update.panelId && id != update.applicationsId) unregisterKey(id);
    captureId = update.captureId; panelId = update.panelId; applicationsId = update.applicationsId;
    captureSequence = update.capture; panelSequence = update.panel; applicationsSequence = update.applications;
    registrationError.clear(); refresh();
}
bool TrayIcon::registerKey(const QKeySequence &sequence, int id)
{
    if (sequence.count() != 1 || qEnvironmentVariableIsSet("SILO_DISABLE_HOTKEYS")) return false;
#ifdef Q_OS_WIN
    const auto combo = sequence[0]; const int key = combo.key(); const auto mods = combo.keyboardModifiers();
    unsigned int modifiers = MOD_NOREPEAT;
    if (mods.testFlag(Qt::ControlModifier)) modifiers |= MOD_CONTROL;
    if (mods.testFlag(Qt::AltModifier)) modifiers |= MOD_ALT;
    if (mods.testFlag(Qt::ShiftModifier)) modifiers |= MOD_SHIFT;
    if (mods.testFlag(Qt::MetaModifier)) modifiers |= MOD_WIN;
    unsigned int vk = 0;
    if (key >= Qt::Key_A && key <= Qt::Key_Z) vk = 'A' + key - Qt::Key_A;
    else if (key >= Qt::Key_0 && key <= Qt::Key_9) vk = '0' + key - Qt::Key_0;
    else if (key >= Qt::Key_F1 && key <= Qt::Key_F24) vk = VK_F1 + key - Qt::Key_F1;
    else switch (key) {
        case Qt::Key_Print: vk = VK_SNAPSHOT; break;
        case Qt::Key_Space: vk = VK_SPACE; break;
        case Qt::Key_Insert: vk = VK_INSERT; break;
        case Qt::Key_Home: vk = VK_HOME; break;
        case Qt::Key_End: vk = VK_END; break;
        case Qt::Key_PageUp: vk = VK_PRIOR; break;
        case Qt::Key_PageDown: vk = VK_NEXT; break;
        default: return false;
    }
    if (modifiers == MOD_NOREPEAT && !(key >= Qt::Key_F1 && key <= Qt::Key_F24) && key != Qt::Key_Print) return false;
    return RegisterHotKey(nullptr, id, modifiers, vk) != 0;
#else
    Q_UNUSED(id); return false;
#endif
}
void TrayIcon::unregisterKey(int id) {
#ifdef Q_OS_WIN
    if (id) UnregisterHotKey(nullptr, id);
#else
    Q_UNUSED(id);
#endif
}
bool TrayIcon::nativeEventFilter(const QByteArray &, void *message, qintptr *result) {
#ifdef Q_OS_WIN
    auto *msg = static_cast<MSG *>(message);
    if (msg && msg->message == WM_HOTKEY) {
        if (captureId && int(msg->wParam) == captureId && captureTool) captureTool->captureRegion();
        else if (panelId && int(msg->wParam) == panelId) emit historyRequested();
        else if (applicationsId && int(msg->wParam) == applicationsId) emit applicationsRequested();
        else return false;
        if (result) *result = 0; return true;
    }
#else
    Q_UNUSED(message); Q_UNUSED(result);
#endif
    return false;
}
void TrayIcon::refresh() {
    if (!trayIcon) return;
    const auto settings = AppSettings::createSettings();
    const bool paused = settings.value("history/paused", false).toBool();
    pauseAction->setChecked(paused);
    trayIcon->setToolTip(QStringLiteral("侧影 · %1%2").arg(paused ? QStringLiteral("记录已暂停") : QStringLiteral("运行中"), settings.value("history/mode", "persistent").toString() == "session" ? QStringLiteral(" · 新记录退出后清除") : QString()));
    panelAction->setText(QStringLiteral("打开历史记录") + (panelId ? '\t' + panelSequence : QString()));
    applicationsAction->setText(QStringLiteral("打开应用") + (applicationsId ? '\t' + applicationsSequence : QString()));
    applicationsAction->setToolTip(applicationsId ? QStringLiteral("打开应用 %1").arg(applicationsSequence)
        : applicationsSequence.isEmpty() ? QStringLiteral("可在设置中添加快捷键") : QStringLiteral("快捷键未启用，可在设置中更换"));
    regionAction->setText(QStringLiteral("区域截图") + (captureId ? '\t' + captureSequence : QString()));
    for (auto *action : themeActions) action->setChecked(action->data().toString() == ThemeManager::themeModeFromSettings());
    if (auto *quit = trayMenu->findChild<QAction *>("exitApplication")) quit->setIcon(tintedIcon("shutdown", ThemeManager::paletteFromSettings().text, trayMenu->devicePixelRatioF()));
    if (settingsDialog) settingsDialog->refreshImmediateState();
}
void TrayIcon::openSettingsDialog(int page) {
    if (!settingsDialog) {
        auto *dialog = new SettingsDialog;
        settingsDialog = dialog;
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->applyHotkeys = [this](const QString &capture, const QString &panel) { return applyHotkeys(capture, panel); };
        dialog->applyAllHotkeys = [this](const QString &capture, const QString &panel, const QString &applications) { return prepareHotkeys(capture, panel, applications); };
        dialog->finishHotkeyUpdate = [this](bool commit) { finishHotkeyUpdate(commit); };
        dialog->hotkeyStatus = [this] { return hotkeyStatus(); };
        connect(dialog, &SettingsDialog::settingsUpdated, this, [this] { refresh(); emit settingsUpdated(); });
        connect(dialog, &SettingsDialog::clearHistoryRequested, this, &TrayIcon::clearHistoryRequested);
        connect(dialog, &SettingsDialog::pauseRequested, this, &TrayIcon::pauseRequested);
        connect(dialog, &SettingsDialog::exitRequested, this, &TrayIcon::exitRequested);
        connect(dialog, &SettingsDialog::appearancePreview, this, &TrayIcon::appearancePreview);
        connect(dialog, &QDialog::finished, this, [this] { emit settingsUpdated(); });
    }
    if (page >= 0) settingsDialog->showPage(page);
    settingsDialog->refreshImmediateState(); settingsDialog->show(); settingsDialog->raise(); settingsDialog->activateWindow();
}
QString TrayIcon::hotkeyStatus() const {
    if (!registrationError.isEmpty()) return registrationError;
    return QStringLiteral("截图：%1 · 历史：%2 · 应用：%3")
        .arg(captureId ? captureSequence : QStringLiteral("未启用"), panelId ? panelSequence : QStringLiteral("未启用"),
             applicationsId ? applicationsSequence : QStringLiteral("未设置"));
}
void TrayIcon::notifyStorageFailure() {
    trayIcon->showMessage(QStringLiteral("侧影"), QStringLiteral("最近的变更未能保存。打开面板可查看并重试。"), QSystemTrayIcon::Warning, 3000);
}
void TrayIcon::setThemeMode(const QString &value) {
    const auto mode = ThemeManager::normalizedMode(value);
    auto settings = AppSettings::createSettings(); settings.setValue(AppSettings::kThemeMode, mode); settings.sync();
    if (settingsDialog) settingsDialog->externalTheme(mode);
    emit themeChanged(mode); refresh();
}
bool TrayIcon::hasSettingsDraft() const { return settingsDialog && settingsDialog->hasDraft(); }
bool TrayIcon::applySettingsDraft() { return !settingsDialog || settingsDialog->apply(); }
void TrayIcon::focusSettings() { if (settingsDialog) { settingsDialog->show(); settingsDialog->raise(); settingsDialog->activateWindow(); } }
