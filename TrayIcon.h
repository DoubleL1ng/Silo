#pragma once
#include <QAbstractNativeEventFilter>
#include <QKeySequence>
#include <QObject>
#include <QPointer>
#include <QSystemTrayIcon>
class QAction;
class CaptureTool;
class QMenu;
class SettingsDialog;
class TrayIcon : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
public:
    explicit TrayIcon(QObject *parent = nullptr);
    ~TrayIcon() override;
    void setCaptureTool(CaptureTool *tool) { captureTool = tool; }
    void openSettingsDialog(int page = -1);
    QMenu *menu() const { return trayMenu; }
    bool nativeEventFilter(const QByteArray &, void *, qintptr *) override;
    void refresh();
    void setThemeMode(const QString &mode);
    void notifyStorageFailure();
    bool hasSettingsDraft() const;
    bool applySettingsDraft();
    void focusSettings();
    QString hotkeyStatus() const;
    QString effectivePanelKey() const { return panelId ? panelSequence : QString(); }
signals:
    void trayLeftClicked();
    void settingsUpdated();
    void clearHistoryRequested();
    void pauseRequested();
    void exitRequested();
    void appearancePreview(const QString &theme, int width);
    void themeChanged(const QString &theme);
private:
    QSystemTrayIcon *trayIcon;
    QMenu *trayMenu;
    QAction *pauseAction, *panelAction, *regionAction;
    QList<QAction *> themeActions;
    QPointer<SettingsDialog> settingsDialog;
    CaptureTool *captureTool = nullptr;
    int captureId = 0, panelId = 0;
    int nextId = 1100;
    QString captureSequence, panelSequence;
    QString registrationError;
    QString applyHotkeys(const QString &capture, const QString &panel);
    bool registerKey(const QKeySequence &sequence, int id);
    void unregisterKey(int id);
};
