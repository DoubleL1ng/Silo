#pragma once
#include "HistoryEntry.h"
#include <QCache>
#include <QMainWindow>
#include <QPointer>
#include <QTimer>
#include <functional>
class CaptureTool;
class ClipboardService;
class HistoryModel;
class HistoryPersistence;
class HistoryItemDelegate;
class HistoryDetail;
class TrayIcon;
class QListView;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QToolButton;
class QLabel;
class QPushButton;
class QPropertyAnimation;
class DockStrip;
class MainWindow : public QMainWindow {
    Q_OBJECT
    Q_PROPERTY(qreal revealProgress READ revealProgress WRITE setRevealProgress)
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();
    void activateFromSecondInstance();
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
private:
    friend int runUiChecks();
    friend int runFixChecks();
    HistoryModel *model;
    HistoryPersistence *persistence;
    ClipboardService *clipboard;
    CaptureTool *capture;
    TrayIcon *tray;
    HistoryItemDelegate *delegate;
    HistoryDetail *detail;
    QListView *list;
    QWidget *panel, *searchArea;
    QLineEdit *search;
    QComboBox *type;
    QCheckBox *onlyFavorites;
    QToolButton *pin;
    QToolButton *github, *themeButton, *settingsButton, *exitButton, *searchButton;
    DockStrip *dockStrip;
    QLabel *empty, *status, *feedback, *resultCount, *motionLayer;
    QPushButton *clearFilter, *retry, *resume, *undo;
    QTimer saveTimer, searchTimer, hoverTimer, hideTimer, feedbackTimer, pendingNoticeTimer;
    QPropertyAnimation *animation;
    bool docked = false, pinned = false, keyboardSession = false, dragging = false;
    bool capturing = false, exiting = false, loading = true;
    bool notifiedFailure = false;
    bool clearPending = false;
    QPoint dragStart, dragOffset;
    bool stripPressed = false;
    int panelWidth = 336;
    int operationHolds = 0;
    int appliedLimit = -1, appliedRetention = -1;
    QString appliedRecordMode;
    QString themeMode;
    QString paletteKey;
    qreal progress = 1.0;
    QRect motionBounds;
    bool motionLeft = false;
    bool motionPointerHeld = false;
    qreal revealProgress() const { return progress; }
    void setRevealProgress(qreal value);
    void prepareMotionGeometry();
    void finishMotion();
    void positionOverlays();
    QString anchorId, selectedId;
    int anchorOffset = 0, oldScroll = 0;
    int selectedRow = -1;
    quint64 imageRequest = 1000000;
    void setupUi();
    void refreshSettings();
    void previewAppearance(const QString &mode, int width);
    void refreshState();
    void showFeedback(const QString &text);
    void pauseRecording();
    void showPanel(bool keyboard = false);
    void dockPanel(bool animated = true);
    bool holdOpen() const;
    void considerHide();
    QRect workArea() const;
    QRect expandedRect() const;
    QRect stripRect() const;
    void applyGeometry(const QRect &rect, bool animated);
    void toggleSearch();
    void resetFilter();
    bool escapeSearch();
    void copyEntry(const QString &id, bool plainOnly = false);
    void withImage(const QString &id, std::function<void(QImage)> action);
    void showDetail(const QString &id);
    void showEntryMenu(const QString &id, QPoint pos = {});
    void clearHistory();
    void queueSave(bool clearBoundary = false);
    void saveNow();
    bool drainSaves(int timeoutMs);
    void requestExit();
};
