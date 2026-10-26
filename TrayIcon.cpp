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
#ifdef Q_OS_WIN
#include <windows.h>
#endif

TrayIcon::TrayIcon(QObject *parent) : QObject(parent)
{
    trayIcon = new QSystemTrayIcon(QIcon(QStringLiteral(":/icons/silo_logo.ico")), this);
    trayMenu = new QMenu;
    panelAction = trayMenu->addAction(QStringLiteral("打开历史记录"));
    connect(panelAction, &QAction::triggered, this, &TrayIcon::trayLeftClicked);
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
    connect(trayIcon, &QSystemTrayIcon::messageClicked, this, &TrayIcon::trayLeftClicked);
    connect(trayMenu, &QMenu::aboutToShow, this, &TrayIcon::refresh);
    const auto config = AppSettings::createSettings();
    captureSequence = QKeySequence(config.value(AppSettings::kCaptureHotkey, AppSettings::kDefaultCaptureHotkey).toString()).toString(QKeySequence::PortableText);
    panelSequence = QKeySequence(config.value("shortcuts/panel", "Ctrl+Shift+V").toString()).toString(QKeySequence::PortableText);
    captureId = ++nextId;
    if (!registerKey(QKeySequence(captureSequence), captureId)) captureId = 0;
    panelId = ++nextId;
    if (captureSequence == panelSequence || !registerKey(QKeySequence(panelSequence), panelId)) panelId = 0;
    if (!captureId || !panelId) registrationError = QStringLiteral("部分快捷键无法使用，可能已被其他程序占用。截图：%1；历史：%2。仍可点击按钮操作。")
        .arg(captureId ? captureSequence : QStringLiteral("未启用"), panelId ? panelSequence : QStringLiteral("未启用"));
    qApp->installNativeEventFilter(this); refresh(); trayIcon->show();
}
TrayIcon::~TrayIcon() {
    qApp->removeNativeEventFilter(this); unregisterKey(captureId); unregisterKey(panelId);
    if (settingsDialog) delete settingsDialog;
    delete trayMenu;
}
QString TrayIcon::applyHotkeys(const QString &capture, const QString &panel)
{
    const QKeySequence captureKey(capture, QKeySequence::PortableText), panelKey(panel, QKeySequence::PortableText);
    if (captureKey.count() != 1 || panelKey.count() != 1 || captureKey == panelKey) return QStringLiteral("请为截图和历史分别设置一组不同的快捷键。原快捷键仍然有效。");
    const QString targetCapture = captureKey.toString(QKeySequence::PortableText), targetPanel = panelKey.toString(QKeySequence::PortableText);
    QHash<QString, int> existing;
    if (captureId) existing[captureSequence] = captureId;
    if (panelId) existing[panelSequence] = panelId;
    QSet<int> staged;
    auto acquire = [&](const QString &text) {
        if (existing.contains(text)) return existing.value(text);
        const int id = ++nextId;
        if (!registerKey(QKeySequence(text, QKeySequence::PortableText), id)) return 0;
        staged.insert(id); return id;
    };
    const int newCapture = acquire(targetCapture);
    const int newPanel = newCapture ? acquire(targetPanel) : 0;
    if (!newCapture || !newPanel) {
        for (int id : staged) unregisterKey(id);
        return QStringLiteral("这个快捷键无法使用，请换一组。当前截图：%1；历史：%2。").arg(captureId ? captureSequence : QStringLiteral("未启用"), panelId ? panelSequence : QStringLiteral("未启用"));
    }
    for (int id : {captureId, panelId}) if (id && id != newCapture && id != newPanel) unregisterKey(id);
    captureId = newCapture; panelId = newPanel; captureSequence = targetCapture; panelSequence = targetPanel; registrationError.clear(); refresh(); return {};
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
        if (int(msg->wParam) == captureId && captureTool) captureTool->captureRegion();
        else if (int(msg->wParam) == panelId) emit trayLeftClicked();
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
    return registrationError.isEmpty() ? (captureId && panelId ? QStringLiteral("截图：%1 · 打开历史：%2").arg(captureSequence, panelSequence) : QStringLiteral("快捷键未启用，仍可通过按钮和托盘操作。")) : registrationError;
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
