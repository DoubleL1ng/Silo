#pragma once
#include "AppSettings.h"
#include <QMainWindow>
#include <QTimer>
#include <QPropertyAnimation>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QShowEvent>
#include <QVBoxLayout>
#include <QPushButton>
#include <QListWidget>
#include <QLabel>
#include <QtGlobal>

class TrayIcon;
class CaptureTool;
class HistoryItemDelegate;
class QToolButton;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();
    void activateFromSecondInstance();

protected:
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void checkEdgeDocking();
    void onClipboardChanged();
    void addClipboardItem(const QVariant &data, int itemType = -1);
    void onItemClicked(QListWidgetItem *item); 
    void onCustomContextMenu(const QPoint &pos); 
    void onSettingsUpdated();
    void clearClipboardHistory();
    void onSettingsDialogVisibilityChanged(bool visible);
    void onRegionCaptureStateChanged(bool active);
    void onPreviewDialogStateChanged(bool visible);
    void onOpenSettings();
    void onOpenGitHub();
    void onTogglePinned(bool checked);
    void onRequestExit();
    void onTrayLeftClicked();

private:
    void setupUI();
    void applyTheme();
    bool isLightTheme() const;
    void updateThemeToggleUi();
    QString currentThemeMode() const;
    void updateTopBarIcons();
    int currentHistoryLimit() const;
    void enforceHistoryLimit();
    void setDockContentVisible(bool visible);
    bool shouldSuppressSidebar() const;
    QRect dockTriggerRect() const;
    void updateDockMask();
    void dockSidebar(bool animated);
    void expandSidebar(bool force = false);
    void revealSidebarWithHold();
    void updatePinnedUi();
    void applySuppressionState();
    void onToggleTheme();
    void relayoutHistoryItems();
    void saveDockStripTop(int top);
    int autoDockDelayMs() const;
    AppSettings::ThemePalette currentPalette() const;
    void restoreHistoryItem(QListWidgetItem *item);
    void copyHistoryDataToClipboard(const QVariant &data, int itemType);
    int itemTypeOf(const QVariant &data) const;

    // 收藏 / 过滤 / 持久化
    void toggleFavorite(QListWidgetItem *item);
    void setClipboardActiveItem(QListWidgetItem *item);
    int favoriteCount() const;
    void persistHistory();
    void loadHistory();
    void removeHistoryRow(int row);

    TrayIcon *tray; 
    CaptureTool *captureTool;
    
    QWidget *centralWidget;
    QVBoxLayout *mainLayout;
    QListWidget *historyList;
    HistoryItemDelegate *historyDelegate = nullptr;
    QToolButton *githubButton = nullptr;
    QToolButton *pinButton = nullptr;
    QToolButton *themeToggleButton = nullptr;
    QToolButton *settingsButton = nullptr;
    QToolButton *exitButton = nullptr;
    
    QTimer *edgeTimer;
    QPropertyAnimation *animation;
    QTimer *hoverRevealTimer = nullptr;
    QTimer *leaveDockTimer = nullptr;
    bool isDocked; 
    int normalWidth; 
    int dockTriggerWidth = 2;
    int dockTriggerHeight = 96;
    int rightMargin = 10;
    QTimer *trayRevealHoldTimer = nullptr;
    bool trayRevealHoldActive = false;
    bool startupHoldApplied = false;
    bool sidebarPinned = false;
    bool dockDragEnabled = AppSettings::kDefaultDockStripAllowDrag;
    bool dockDragging = false;
    int dockDragOffsetY = 0;
    int dockStripTop = -1;
    bool settingsDialogVisible = false;
    bool regionCaptureActive = false;
    bool regionCaptureShouldHideSidebar = false;
    bool previewDialogVisible = false;
    QString themeMode = AppSettings::kDefaultThemeMode;
    bool historyLoading = false;
    
    // 新增：用于防止剪贴板无限复制的锁
    bool ignoreClipboardChange = false;
    QString lastClipboardSignature;
    qint64 lastClipboardChangeAtMs = 0;
};
