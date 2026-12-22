#include "MainWindow.h"
#include "ExitDialog.h"
#include "SidebarEmptyState.h"
#include <QStyle>
#include "LauncherPage.h"
#include <QStackedWidget>
#include <QButtonGroup>
#include "AppSettings.h"
#include "CaptureTool.h"
#include "ClipboardService.h"
#include "FileSaver.h"
#include "HistoryDetail.h"
#include "HistoryItemDelegate.h"
#include "HistoryModel.h"
#include "HistoryRepository.h"
#include "ImageCache.h"
#include "SettingsDialog.h"
#include "ThemeManager.h"
#include "TrayIcon.h"
#include "WindowPlacement.h"
#include "DockStrip.h"
#include "UiIcons.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QEventLoop>
#include <QFileInfo>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>

#include <QPropertyAnimation>
#include <QPushButton>
#include <QRegion>
#include <QScreen>
#include <QScrollBar>
#include <QShortcut>
#include <QStyleHints>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWindow>
#include <QSignalBlocker>
#include <memory>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
constexpr int toolbarIconSize = 14;
constexpr int kPanelShadowMargin = 10;

class PanelShell final : public QWidget {
public:
    explicit PanelShell(QWidget *parent) : QWidget(parent) {
        setAttribute(Qt::WA_TranslucentBackground);
    }
    QPointer<QWidget> target;
    QPointer<QWidget> motion;
    bool dark = false;
protected:
    void paintEvent(QPaintEvent *) override {
        if (!target || !target->isVisible() || (motion && motion->isVisible())) return;
        const QRectF surface(target->geometry());
        if (surface.isEmpty()) return;
        QPainter p(this);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        constexpr qreal radius = 12;
        for (int layer = 9; layer >= 1; --layer) {
            const qreal spread = layer * 0.9;
            const qreal weight = 1.0 - layer / 11.0;
            const int alpha = qRound((dark ? 22 : 12) * weight * weight);
            p.setBrush(QColor(0, 0, 0, alpha));
            p.drawRoundedRect(surface.adjusted(-spread, -spread, spread, spread).translated(0, 2),
                              radius + spread, radius + spread);
        }
    }
};
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("侧影"));
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground);
    model = new HistoryModel(this); persistence = new HistoryPersistence(this); clipboard = new ClipboardService(this);
    capture = new CaptureTool(this); tray = new TrayIcon(this); tray->setCaptureTool(capture);
    detail = new HistoryDetail(model, persistence);
    dockStrip = new DockStrip;
    setupUi();
    animation = new QPropertyAnimation(this, "revealProgress", this); animation->setDuration(180); animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(animation, &QPropertyAnimation::finished, this, &MainWindow::finishMotion);
    qApp->installEventFilter(this);
    for (auto *timer : {&saveTimer, &searchTimer, &hoverTimer, &hideTimer, &feedbackTimer, &pendingNoticeTimer}) timer->setSingleShot(true);
    saveTimer.setInterval(180); searchTimer.setInterval(120); hoverTimer.setInterval(250);
    connect(&saveTimer, &QTimer::timeout, this, &MainWindow::saveNow);
    connect(&searchTimer, &QTimer::timeout, this, [this] { model->filter(search->text(), type->currentIndex(), onlyFavorites->isChecked()); refreshState(); });
    connect(&hoverTimer, &QTimer::timeout, this, [this] { if (docked && dockStrip->geometry().contains(QCursor::pos())) showPanel(false); });
    connect(&hideTimer, &QTimer::timeout, this, [this] { if (!holdOpen() && !geometry().contains(QCursor::pos())) dockPanel(); });
    connect(&feedbackTimer, &QTimer::timeout, feedback, &QWidget::hide);
    connect(&pendingNoticeTimer, &QTimer::timeout, this, [this] { model->refreshPendingRows(); refreshState(); });
    auto *edge = new QTimer(this); edge->setInterval(280); connect(edge, &QTimer::timeout, this, &MainWindow::considerHide); edge->start();
    connect(model, &HistoryModel::changed, this, &MainWindow::queueSave);
    connect(model, &HistoryModel::stateChanged, this, &MainWindow::refreshState);
    connect(model, &HistoryModel::feedback, this, &MainWindow::showFeedback);
    connect(model, &HistoryModel::undoChanged, this, [this](bool available) { historyUndoAvailable = available; undo->setVisible(available && currentPage == SidebarPage::Clipboard); positionOverlays(); });
    connect(model, &HistoryModel::thumbnailRequested, this, [this](const QString &id, const QString &file) {
        QTimer::singleShot(0, this, [this, id, file] {
            const auto *entry = model->find(id);
            if (!entry) return;
            if (!entry->image.isNull()) model->thumbnailReady(id, entry->image.scaled(640, 280, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            else persistence->readThumbnail(id, file);
        });
    });
    connect(persistence, &HistoryPersistence::thumbnailReady, model, &HistoryModel::thumbnailReady);
    connect(undo, &QPushButton::clicked, model, &HistoryModel::undoRemove);
    connect(clipboard, &ClipboardService::collected, this, [this](const HistoryEntry &entry) { if (!exiting) model->add(entry); });
    connect(clipboard, &ClipboardService::currentChanged, model, &HistoryModel::setCurrent);
    connect(model, &HistoryModel::structureAboutToChange, this, &MainWindow::captureHistoryViewport);
    connect(model, &HistoryModel::structureChanged, this, [this] {
        // Collection and saving continue on both pages. Restore visual anchors
        // only when the history page is actually being used.
        if (currentPage == SidebarPage::Clipboard && !docked) restoreHistoryViewport();
        refreshState();
    });
    connect(persistence, &HistoryPersistence::loaded, this, [this](const LoadResult &result) {
        loading = false; model->setLoaded(result); refreshState();
        if (!result.error.isEmpty()) showFeedback(result.error);
        if (result.legacy && result.writable) queueSave();
        if (AppSettings::createSettings().value("history/retentionDays", 0).toInt() > 0 && !result.legacy) model->applyPolicy();
        auto settings = AppSettings::createSettings();
        if (!settings.value("ui/onboardingDismissed", false).toBool() && result.entries.isEmpty() && result.error.isEmpty()) {
            const auto palette = ThemeManager::paletteForMode(themeMode);
            const auto dpr = devicePixelRatioF();
            onboardingBanner = new QFrame(historyPage);
            onboardingBanner->setObjectName("onboardingBanner");
            auto *bannerLayout = new QHBoxLayout(onboardingBanner);
            bannerLayout->setContentsMargins(10, 8, 6, 8);
            bannerLayout->setSpacing(8);
            onboardingIcon = new QLabel(onboardingBanner);
            onboardingIcon->setFixedSize(16, 16);
            onboardingIcon->setPixmap(tintedIcon("info", palette.accent, dpr, 15).pixmap(QSize(15, 15), dpr));
            bannerLayout->addWidget(onboardingIcon, 0, Qt::AlignVCenter);
            auto *text = new QLabel(QStringLiteral("复制后在这里找回，单击记录即可复制。%1").arg(tray->effectivePanelKey().isEmpty() ? QString() : tray->effectivePanelKey() + QStringLiteral(" 呼出面板。")), onboardingBanner);
            text->setObjectName("onboardingText");
            text->setWordWrap(true);
            bannerLayout->addWidget(text, 1);
            onboardingClose = new QToolButton(onboardingBanner);
            onboardingClose->setObjectName("bannerClose");
            onboardingClose->setFixedSize(24, 24);
            onboardingClose->setIconSize(QSize(12, 12));
            onboardingClose->setIcon(tintedIcon("close", palette.secondaryText, dpr, 12));
            onboardingClose->setToolTip(QStringLiteral("关闭提示"));
            onboardingClose->setAccessibleName(QStringLiteral("关闭提示"));
            bannerLayout->addWidget(onboardingClose, 0, Qt::AlignVCenter);
            static_cast<QVBoxLayout *>(historyPage->layout())->insertWidget(2, onboardingBanner);
            connect(onboardingClose, &QToolButton::clicked, this, [this] {
                AppSettings::createSettings().setValue("ui/onboardingDismissed", true);
                if (onboardingBanner) { onboardingBanner->deleteLater(); onboardingBanner = nullptr; onboardingIcon = nullptr; onboardingClose = nullptr; }
            });
        }
    });
    connect(persistence, &HistoryPersistence::saved, this, [this](const SaveResult &result) {
        model->saved(result); refreshState();
        if (!result.error.isEmpty() && !notifiedFailure && (docked || !isActiveWindow())) { notifiedFailure = true; tray->notifyStorageFailure(); }
        if (result.error.isEmpty()) notifiedFailure = false;
    });
    connect(tray, &TrayIcon::trayLeftClicked, this, &MainWindow::activateFromSecondInstance);
    connect(tray, &TrayIcon::historyRequested, this, [this] { selectPage(SidebarPage::Clipboard, false); showPanel(true); });
    connect(tray, &TrayIcon::applicationsRequested, this, [this] { selectPage(SidebarPage::Applications, false); showPanel(true); });
    connect(tray, &TrayIcon::settingsUpdated, this, &MainWindow::refreshSettings);
    connect(tray, &TrayIcon::clearHistoryRequested, this, &MainWindow::clearHistory);
    connect(tray, &TrayIcon::pauseRequested, this, &MainWindow::pauseRecording);
    connect(tray, &TrayIcon::exitRequested, this, &MainWindow::requestExit);
    connect(tray, &TrayIcon::appearancePreview, this, &MainWindow::previewAppearance);
    connect(tray, &TrayIcon::themeChanged, this, [this](const QString &mode) { previewAppearance(mode, panelWidth); });
    connect(detail, &HistoryDetail::copyRequested, this, &MainWindow::copyEntry);
    connect(detail, &HistoryDetail::menuRequested, this, [this](const QString &id) { showEntryMenu(id); });
    connect(detail, &QDialog::finished, this, [this] {
        const auto index = model->indexForId(detail->entryId());
        if (index.isValid()) list->setCurrentIndex(index);
        if (currentPage == SidebarPage::Clipboard && QApplication::applicationState() == Qt::ApplicationActive && !docked && !capturing) { activateWindow(); list->setFocus(); }
    });
    capture->transientUsage = [this] { return model->transientBytes(); };
    capture->acceptCapture = [this](const QImage &image) {
        capture->lastError.clear();
        HistoryEntry entry; entry.type = ContentType::Image; entry.image = image; entry.imageSize = image.size();
        entry.thumbnail = image.scaled(640, 280, Qt::KeepAspectRatio, Qt::SmoothTransformation); entry.fingerprint = contentFingerprint(entry);
        if (!clipboard->copy(entry)) { capture->lastError = QStringLiteral("未能复制，请重试。"); showFeedback(capture->lastError); return false; }
        if (!model->add(entry)) { capture->lastError = QStringLiteral("已复制，未加入历史。历史容量已满，可保存到文件。"); return false; }
        showFeedback(QStringLiteral("已复制")); return true;
    };
    connect(capture, &CaptureTool::regionCaptureStateChanged, this, [this](bool active) { capturing = active; hoverTimer.stop(); hideTimer.stop(); });
    connect(capture, &CaptureTool::previewDialogStateChanged, this, [this](bool) { considerHide(); });
    connect(capture, &CaptureTool::feedback, this, &MainWindow::showFeedback);
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] { if (themeMode == "system") previewAppearance(themeMode, panelWidth); });
    auto watchScreen = [this](QScreen *screen) { connect(screen, &QScreen::availableGeometryChanged, this, [this] { applyGeometry(docked ? stripRect() : expandedRect(), false); }); };
    for (auto *screen : QApplication::screens()) watchScreen(screen);
    connect(qApp, &QGuiApplication::screenAdded, this, watchScreen);
    connect(qApp, &QGuiApplication::screenRemoved, this, [this] { applyGeometry(docked ? stripRect() : expandedRect(), false); });
    refreshSettings(); persistence->load();
}
MainWindow::~MainWindow() { qApp->removeEventFilter(this); delete dockStrip; delete detail; delete capture; delete tray; delete persistence; }
void MainWindow::setupUi()
{
    auto *shell = new PanelShell(this); setCentralWidget(shell);
    panel = new QWidget(shell); panel->setObjectName("centralWidget");
    shell->target = panel;
    motionLayer = new QLabel(shell); motionLayer->setObjectName("sidebarMotionLayer");
    shell->motion = motionLayer;
    motionLayer->setAlignment(Qt::AlignLeft | Qt::AlignTop); motionLayer->setStyleSheet("background: transparent; border: none; padding: 0px; margin: 0px;");
    motionLayer->setAttribute(Qt::WA_TransparentForMouseEvents); motionLayer->hide();
    auto *outerLayout = new QVBoxLayout(panel); outerLayout->setContentsMargins(16, 12, 16, 12); outerLayout->setSpacing(12);
    auto *bar = new QHBoxLayout; bar->setSpacing(4);
    logo = new QLabel(panel); logo->setFixedSize(20, 20); bar->addWidget(logo);
    auto *brand = new QLabel(QStringLiteral("侧影"), panel);
    brand->setObjectName("appTitle");
    bar->addWidget(brand);
    bar->addStretch();
    auto iconButton = [this](const QString &name) { auto *button = new QToolButton(panel); button->setObjectName("topActionButton"); button->setFixedSize(32, 32); button->setIconSize(QSize(toolbarIconSize, toolbarIconSize)); button->setToolButtonStyle(Qt::ToolButtonIconOnly); button->setAccessibleName(name); button->setToolTip(name); return button; };
    github = iconButton("GitHub"); bar->addWidget(github); connect(github, &QToolButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(AppSettings::kGitHubUrl)); });
    themeButton = iconButton(QStringLiteral("切换主题")); bar->addWidget(themeButton); connect(themeButton, &QToolButton::clicked, this, [this] { tray->setThemeMode(ThemeManager::isLightModeValue(themeMode) ? "dark" : "light"); });
    pin = iconButton(QStringLiteral("固定面板")); pin->setCheckable(true); bar->addWidget(pin);
    connect(pin, &QToolButton::toggled, this, [this](bool value) { pinned = value; AppSettings::createSettings().setValue(AppSettings::kSidebarPinned, value); pin->setToolTip(value ? QStringLiteral("已固定面板") : QStringLiteral("固定面板")); });
    settingsButton = iconButton(QStringLiteral("设置")); bar->addWidget(settingsButton); connect(settingsButton, &QToolButton::clicked, this, [this] { tray->openSettingsDialog(); });
    exitButton = iconButton(QStringLiteral("退出侧影")); exitButton->setProperty("closeAction", true); bar->addWidget(exitButton); connect(exitButton, &QToolButton::clicked, this, &MainWindow::requestExit); outerLayout->addLayout(bar);
    auto *navigation = new QWidget(panel); navigation->setObjectName("pageNavigation"); navigation->setFixedHeight(36);
    auto *navigationLayout = new QHBoxLayout(navigation); navigationLayout->setContentsMargins(3, 3, 3, 3); navigationLayout->setSpacing(3);
    auto *navigationGroup = new QButtonGroup(navigation); navigationGroup->setExclusive(true);
    auto makeTab = [&](const QString &name) {
        auto *button = new QToolButton(navigation); button->setText(name); button->setAccessibleName(name);
        button->setObjectName("pageTab"); button->setCheckable(true); button->setFixedHeight(30);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed); navigationGroup->addButton(button); navigationLayout->addWidget(button, 1); return button;
    };
    clipboardTab = makeTab(QStringLiteral("剪贴板")); applicationsTab = makeTab(QStringLiteral("应用"));
    outerLayout->addWidget(navigation);
    pages = new QStackedWidget(panel); pages->setObjectName("sidebarPages");
    pages->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding); outerLayout->addWidget(pages, 1);
    historyPage = new QWidget(pages); historyPage->setObjectName("clipboardPage"); pages->addWidget(historyPage);
    auto *layout = new QVBoxLayout(historyPage); layout->setContentsMargins(0, 0, 0, 0); layout->setSpacing(12);
    auto *captureRow = new QHBoxLayout; captureRow->setSpacing(8);
    region = new QPushButton(QStringLiteral("区域截图"), panel); region->setObjectName("captureActionButton"); region->setProperty("accent", true); region->setFixedHeight(36); region->setIconSize(QSize(16, 16)); captureRow->addWidget(region, 1);
    full = new QPushButton(QStringLiteral("全屏截图"), panel); full->setObjectName("captureActionButton"); full->setFixedHeight(36); full->setIconSize(QSize(16, 16)); captureRow->addWidget(full, 1); connect(full, &QPushButton::clicked, capture, &CaptureTool::captureFullScreen); layout->addLayout(captureRow);
    connect(region, &QPushButton::clicked, capture, &CaptureTool::captureRegion);
    auto *historyBar = new QHBoxLayout;
    resultCount = new QLabel(QStringLiteral("历史记录"), panel); resultCount->setObjectName("historyTitle"); historyBar->addWidget(resultCount); historyBar->addStretch();
    searchButton = iconButton(QStringLiteral("搜索历史 Ctrl+F")); searchButton->setCheckable(true); historyBar->addWidget(searchButton); layout->addLayout(historyBar);
    connect(searchButton, &QToolButton::clicked, this, [this](bool checked) {
        if (checked) toggleSearch();
        else { resetFilter(); searchButton->setChecked(false); searchArea->hide(); list->setFocus(); }
    });
    searchArea = new QWidget(panel); auto *searchLayout = new QVBoxLayout(searchArea); searchLayout->setContentsMargins(0, 0, 0, 0); searchLayout->setSpacing(8);
    search = new QLineEdit(searchArea); search->setPlaceholderText(QStringLiteral("搜索历史")); search->setClearButtonEnabled(false);
    searchLeadingAction = search->addAction(QIcon(), QLineEdit::LeadingPosition);
    searchClearAction = search->addAction(QIcon(), QLineEdit::TrailingPosition);
    searchClearAction->setVisible(false);
    searchClearAction->setToolTip(QStringLiteral("清除搜索"));
    connect(searchClearAction, &QAction::triggered, this, [this] { search->clear(); search->setFocus(); });
    searchLayout->addWidget(search);
    // Keep QComboBox and QCheckBox hidden as backing controls synced with filter chips.
    type = new QComboBox(searchArea); type->addItems({QStringLiteral("全部"), QStringLiteral("文字"), QStringLiteral("图片"), QStringLiteral("文件")}); type->hide();
    onlyFavorites = new QCheckBox(QStringLiteral("只看收藏"), searchArea); onlyFavorites->hide();
    auto *chipRow = new QHBoxLayout; chipRow->setContentsMargins(0, 0, 0, 0); chipRow->setSpacing(5);
    typeChipGroup = new QButtonGroup(searchArea); typeChipGroup->setExclusive(true);
    const QStringList chipLabels{QStringLiteral("全部"), QStringLiteral("文字"), QStringLiteral("图片"), QStringLiteral("文件")};
    for (int i = 0; i < chipLabels.size(); ++i) {
        auto *chip = new QPushButton(chipLabels[i], searchArea);
        chip->setObjectName("filterChip"); chip->setCheckable(true); chip->setChecked(i == 0);
        chip->setCursor(Qt::PointingHandCursor); chip->setAutoDefault(false);
        typeChipGroup->addButton(chip, i); chipRow->addWidget(chip);
    }
    favChip = new QPushButton(QStringLiteral("收藏"), searchArea);
    favChip->setObjectName("filterChip"); favChip->setCheckable(true);
    favChip->setIconSize(QSize(12, 12)); favChip->setCursor(Qt::PointingHandCursor); favChip->setAutoDefault(false);
    chipRow->addWidget(favChip);
    chipRow->addStretch();
    searchLayout->addLayout(chipRow);
    searchArea->hide(); layout->addWidget(searchArea);
    connect(typeChipGroup, &QButtonGroup::idClicked, this, [this](int id) { type->setCurrentIndex(id); });
    connect(favChip, &QPushButton::toggled, this, [this](bool checked) { onlyFavorites->setChecked(checked); });
    connect(search, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (searchClearAction) searchClearAction->setVisible(!text.isEmpty());
        searchTimer.start();
    });
    connect(type, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (typeChipGroup) {
            if (auto *btn = typeChipGroup->button(idx)) { QSignalBlocker b(typeChipGroup); btn->setChecked(true); }
        }
        searchTimer.start();
    });
    connect(onlyFavorites, &QCheckBox::toggled, this, [this](bool checked) {
        if (favChip) {
            { QSignalBlocker b(favChip); favChip->setChecked(checked); }
            const auto palette = ThemeManager::paletteForMode(themeMode);
            favChip->setIcon(tintedIcon("favorite", checked ? palette.accent : palette.secondaryText, devicePixelRatioF(), 12));
        }
        searchTimer.start();
    });
    connect(search, &QLineEdit::returnPressed, this, [this] {
        for (int i = 0; i < model->rowCount(); ++i) if (!model->idAt(model->index(i)).isEmpty()) { list->setCurrentIndex(model->index(i)); list->setFocus(); break; }
    });
    list = new QListView(panel); list->setModel(model); list->setMouseTracking(true); list->setUniformItemSizes(false); list->setResizeMode(QListView::Adjust); list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel); list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setContextMenuPolicy(Qt::CustomContextMenu); list->setAccessibleName(QStringLiteral("剪贴板历史"));
    delegate = new HistoryItemDelegate(list); list->setItemDelegate(delegate); layout->addWidget(list, 1);
    connect(list, &QListView::clicked, this, [this](const QModelIndex &index) {
        const auto id = model->idAt(index);
        if (id.isEmpty()) { if (index.data(HistoryModel::HeaderRole).toString().contains(QStringLiteral("收藏"))) model->setFavoritesCollapsed(!model->favoritesCollapsed); return; }
        const auto rect = list->visualRect(index); const auto point = list->viewport()->mapFromGlobal(QCursor::pos());
        if (point.x() >= rect.right() - 70 && point.y() < rect.top() + 34) return;
        copyEntry(id);
    });
    connect(delegate, &HistoryItemDelegate::favoriteRequested, this, [this](const QString &id) { QTimer::singleShot(0, this, [this, id] { model->favorite(id); }); });
    connect(delegate, &HistoryItemDelegate::moreRequested, this, [this](const QString &id) { QTimer::singleShot(0, this, [this, id] { showEntryMenu(id); }); });
    connect(list, &QListView::customContextMenuRequested, this, [this](const QPoint &pos) { showEntryMenu(model->idAt(list->indexAt(pos)), list->viewport()->mapToGlobal(pos)); });
    empty = new SidebarEmptyState(historyPage);
    layout->addWidget(empty, 1);
    connect(empty->action, &QPushButton::clicked, this, [this] {
        if (onlyFavorites->isChecked() || type->currentIndex() || !search->text().isEmpty()) resetFilter();
        else if (clipboard->paused) pauseRecording();
    });
    footer = new QWidget(historyPage);
    footer->setObjectName("historyFooter");
    footer->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *footerLayout = new QVBoxLayout(footer);
    footerLayout->setContentsMargins(0, 6, 0, 0);
    footerLayout->setSpacing(2);
    auto *saveRow = new QHBoxLayout;
    status = new QLabel(footer);
    status->setObjectName("hintLabel");
    status->setWordWrap(true);
    saveRow->addWidget(status, 1);
    retry = new QPushButton(footer);
    saveRow->addWidget(retry);
    footerLayout->addLayout(saveRow);
    auto *modeRow = new QHBoxLayout;
    sessionMode = new QPushButton(QStringLiteral("退出时清除"), footer);
    sessionMode->setToolTip(QStringLiteral("退出时清除本次新增的记录，点击更改记录方式"));
    connect(sessionMode, &QPushButton::clicked, this, [this] { tray->openSettingsDialog(0); });
    modeRow->addWidget(sessionMode);
    modeRow->addStretch();
    resume = new QPushButton(QStringLiteral("已暂停 · 恢复记录"), footer);
    modeRow->addWidget(resume);
    for (auto *button : {retry, sessionMode, resume}) {
        button->setObjectName("footerAction");
        button->setIconSize(QSize(14, 14));
        button->setCursor(Qt::PointingHandCursor);
    }
    footerLayout->addLayout(modeRow);
    layout->addWidget(footer);
    undo = new QPushButton(QStringLiteral("撤销删除"), panel); undo->hide();
    connect(retry, &QPushButton::clicked, this, [this] { if (model->writable) saveNow(); else { loading = true; persistence->load(); refreshState(); } });
    connect(resume, &QPushButton::clicked, this, &MainWindow::pauseRecording);
    feedback = new QLabel(panel); feedback->setObjectName("feedbackToast"); feedback->setAttribute(Qt::WA_TransparentForMouseEvents); feedback->setWordWrap(true); feedback->setOpenExternalLinks(true); feedback->hide();
    launcher = new LauncherPage(pages); launcher->setObjectName("launcherPage"); pages->addWidget(launcher);
    connect(launcher, &LauncherPage::launchRequested, this, [this](const QString &requestId) {
        launchInteractions.insert(requestId, interactionEpoch);
    });
    connect(launcher, &LauncherPage::launchCompleted, this, [this](const QString &requestId, bool accepted) {
        const auto request = launchInteractions.constFind(requestId);
        if (request == launchInteractions.cend()) return;
        const bool unchanged = request.value() == interactionEpoch;
        launchInteractions.remove(requestId);
        if (accepted && unchanged && currentPage == SidebarPage::Applications && !docked
            && !pinned && !exiting && !capturing && !capture->busy() && !hasTransientWindow()) dockPanel();
    });
    connect(launcher, &LauncherPage::feedback, this, [this](const QString &message) {
        if (currentPage == SidebarPage::Applications && !docked) showFeedback(message);
    });
    connect(launcher, &LauncherPage::holdChanged, this, &MainWindow::considerHide);
    connect(clipboardTab, &QToolButton::clicked, this, [this] { selectPage(SidebarPage::Clipboard); });
    connect(applicationsTab, &QToolButton::clicked, this, [this] { selectPage(SidebarPage::Applications); });
    currentPage = AppSettings::createSettings().value("ui/lastPage", "clipboard").toString() == "applications" ? SidebarPage::Applications : SidebarPage::Clipboard;
    pages->setCurrentIndex(currentPage == SidebarPage::Clipboard ? 0 : 1);
    clipboardTab->setChecked(currentPage == SidebarPage::Clipboard); applicationsTab->setChecked(currentPage == SidebarPage::Applications);
    auto *switchShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Tab), this); switchShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(switchShortcut, &QShortcut::activated, this, [this] { selectPage(currentPage == SidebarPage::Clipboard ? SidebarPage::Applications : SidebarPage::Clipboard); });
    auto *findShortcut = new QShortcut(QKeySequence::Find, this); findShortcut->setContext(Qt::WidgetWithChildrenShortcut); connect(findShortcut, &QShortcut::activated, this, &MainWindow::toggleSearch);
}
void MainWindow::selectPage(SidebarPage page, bool focus)
{
    if (capturing || exiting) return;
    if (animation && (animation->state() == QAbstractAnimation::Running || motionPointerHeld)) {
        animation->stop(); motionLayer->hide(); motionLayer->clear(); panel->setUpdatesEnabled(true);
        setRevealProgress(docked ? 0.0 : 1.0); finishMotion();
    }
    const bool changed = currentPage != page;
    if (changed) {
        ++interactionEpoch;
        if (currentPage == SidebarPage::Clipboard) captureHistoryViewport();
    }
    currentPage = page;
    if (page == SidebarPage::Clipboard) {
        model->reorderIfNeeded();
        if (!docked) restoreHistoryViewport();
    }
    pages->setCurrentIndex(page == SidebarPage::Clipboard ? 0 : 1);
    clipboardTab->setChecked(page == SidebarPage::Clipboard); applicationsTab->setChecked(page == SidebarPage::Applications);
    AppSettings::createSettings().setValue("ui/lastPage", page == SidebarPage::Clipboard ? "clipboard" : "applications");
    undo->setVisible(historyUndoAvailable && page == SidebarPage::Clipboard);
    if (changed) { feedback->hide(); feedbackTimer.stop(); }

    if (focus && !docked) focusCurrentPage();
    positionOverlays();
}
void MainWindow::captureHistoryViewport()
{
    if (historyLayoutPending) return;
    selectedId = model->idAt(list->currentIndex()); selectedRow = list->currentIndex().row();
    oldScroll = list->verticalScrollBar()->value();
    auto anchor = list->indexAt(QPoint(8, 8));
    if (model->idAt(anchor).isEmpty()) anchor = model->index(anchor.row() + 1);
    anchorId = model->idAt(anchor); anchorOffset = list->visualRect(anchor).top();
    historyLayoutPending = true;
}
void MainWindow::restoreHistoryViewport()
{
    if (!historyLayoutPending) return;
    historyLayoutPending = false;
    const auto selected = model->indexForId(selectedId);
    if (selected.isValid()) list->setCurrentIndex(selected);
    else if (!selectedId.isEmpty() && model->rowCount()) {
        const int start = qBound(0, selectedRow, model->rowCount() - 1);
        for (int offset = 0; offset < model->rowCount(); ++offset) {
            const int row = (start + offset) % model->rowCount();
            if (!model->idAt(model->index(row)).isEmpty()) { list->setCurrentIndex(model->index(row)); break; }
        }
    }
    list->doItemsLayout();
    const auto anchor = model->indexForId(anchorId);
    if (oldScroll > 0 && anchor.isValid()) {
        list->scrollTo(anchor, QAbstractItemView::PositionAtTop);
        list->verticalScrollBar()->setValue(list->verticalScrollBar()->value() - anchorOffset);
    } else list->verticalScrollBar()->setValue(oldScroll);
}
void MainWindow::focusCurrentPage()
{
    if (currentPage == SidebarPage::Applications) launcher->focusPage();
    else list->setFocus();
}
void MainWindow::refreshSettings()
{
    const auto settings = AppSettings::createSettings();
    pinned = settings.value(AppSettings::kSidebarPinned, false).toBool();
    { QSignalBlocker block(pin); pin->setChecked(pinned); }
    pin->setToolTip(pinned ? QStringLiteral("已固定面板") : QStringLiteral("固定面板"));
    clipboard->paused = settings.value("history/paused", false).toBool();
    previewAppearance(ThemeManager::themeModeFromSettings(), settings.value("sidebar/width", 336).toInt());
    const int limit = AppSettings::normalizeHistoryMaxItems(settings.value(AppSettings::kHistoryMaxItems, 30).toInt());
    const int retention = settings.value("history/retentionDays", 0).toInt();
    const auto recordMode = settings.value("history/mode", "persistent").toString();
    if (model->ready && appliedLimit >= 0 && (limit != appliedLimit || retention != appliedRetention)) model->applyPolicy();
    if (model->ready && !appliedRecordMode.isEmpty() && recordMode != appliedRecordMode) {
        saveNow(); persistence->separateCommands();
    }
    appliedLimit = limit; appliedRetention = retention; appliedRecordMode = recordMode;
    tray->refresh(); refreshState();
}
void MainWindow::previewAppearance(const QString &mode, int width)
{
    themeMode = ThemeManager::normalizedMode(mode); panelWidth = qBound(300, width, 400);
    qApp->setProperty("siloThemePreview", themeMode);
    const auto palette = ThemeManager::paletteForMode(themeMode);
    const auto key = ThemeManager::controlsStyleSheet(palette);
    if (paletteKey != key) {
        paletteKey = key;
        qApp->setStyleSheet(ThemeManager::dialogStyleSheet(palette)); delegate->setPalette(palette);
        panel->setStyleSheet(ThemeManager::expandedPanelStyleSheet(palette));
        detail->refreshTheme(); capture->refreshTheme(); launcher->refreshTheme(); list->viewport()->update();
        for (auto *w : QApplication::topLevelWidgets()) {
            if (qobject_cast<QDialog *>(w)) ThemeManager::applyNativeFrame(w, palette);
        }
    }
    if (auto *shell = static_cast<PanelShell *>(centralWidget())) {
        shell->dark = QColor(palette.background).lightnessF() < 0.5;
        shell->update();
    }
    const auto dpr = devicePixelRatioF();
    if (searchLeadingAction) searchLeadingAction->setIcon(tintedIcon("search", palette.secondaryText, dpr, 13));
    if (searchClearAction) searchClearAction->setIcon(tintedIcon("close", palette.secondaryText, dpr, 12));
    if (favChip) favChip->setIcon(tintedIcon("favorite", favChip->isChecked() ? palette.accent : palette.secondaryText, dpr, 12));
    if (onboardingIcon) onboardingIcon->setPixmap(tintedIcon("info", palette.accent, dpr, 15).pixmap(QSize(15, 15), dpr));
    if (onboardingClose) onboardingClose->setIcon(tintedIcon("close", palette.secondaryText, dpr, 12));
    logo->setPixmap(tintedIcon("brand", palette.text, dpr, 20).pixmap(QSize(20, 20), dpr));
    region->setIcon(tintedIcon("region", palette.accentText, dpr, 16));
    full->setIcon(tintedIcon("monitor", palette.text, dpr, 16));
    sessionMode->setIcon(tintedIcon("clock", palette.secondaryText, dpr, 14));
    resume->setIcon(tintedIcon("pause", palette.secondaryText, dpr, 14));
    empty->setTint(palette.secondaryText);
    github->setIcon(tintedIcon("github", palette.text, dpr, toolbarIconSize));
    themeButton->setIcon(tintedIcon(ThemeManager::isLightModeValue(themeMode) ? "theme_dark" : "theme_light", palette.text, dpr, toolbarIconSize));
    themeButton->setToolTip(ThemeManager::isLightModeValue(themeMode) ? QStringLiteral("切换为深色") : QStringLiteral("切换为浅色"));
    pin->setIcon(tintedIcon("pin", palette.text, dpr, toolbarIconSize));
    settingsButton->setIcon(tintedIcon("settings", palette.text, dpr, toolbarIconSize));
    exitButton->setIcon(tintedIcon("shutdown", palette.text, dpr, toolbarIconSize));
    searchButton->setIcon(tintedIcon("search", palette.text, dpr, toolbarIconSize));
    dockStrip->color = QColor(clipboard->paused ? palette.accent : palette.secondaryText);
    dockStrip->hoverColor = QColor(palette.accent);
    dockStrip->border = QColor(palette.border);
    dockStrip->radius = qMin(AppSettings::createSettings().value(AppSettings::kDockStripBorderRadius, 3).toInt(), stripRect().width() / 2); dockStrip->update();
    applyGeometry(docked ? stripRect() : expandedRect(), false);
    dockStrip->setGeometry(stripRect());
}
void MainWindow::refreshState()
{
    const auto settings = AppSettings::createSettings();
    const bool filtering = !search->text().isEmpty() || type->currentIndex() || onlyFavorites->isChecked();
    resultCount->setText(filtering ? QStringLiteral("找到 %1 条记录").arg(model->matches()) : QStringLiteral("历史记录"));
    const bool noResults = model->rowCount() == 0;
    list->setVisible(!noResults);
    empty->setVisible(noResults);
    const bool showPause = noResults && !loading && model->writable && !filtering && clipboard->paused;
    if (noResults) {
        if (loading) empty->setContent("clipboard", QStringLiteral("正在读取历史…"));
        else if (!model->writable) empty->setContent("clipboard", QStringLiteral("暂时无法读取历史"), QStringLiteral("原有记录已保留"));
        else if (onlyFavorites->isChecked() && !model->favoriteCount())
            empty->setContent("favorite", QStringLiteral("暂无收藏"), QStringLiteral("点击星标收藏常用内容"), QStringLiteral("查看全部"));
        else if (filtering)
            empty->setContent("search", QStringLiteral("没有找到相关记录"), QStringLiteral("试试其他关键词或筛选条件"), QStringLiteral("清除筛选"));
        else if (showPause)
            empty->setContent("pause", QStringLiteral("已暂停记录"), QStringLiteral("恢复后将继续记录新复制的内容"), QStringLiteral("恢复记录"));
        else empty->setContent("clipboard", QStringLiteral("暂无历史记录"), QStringLiteral("复制的文字、图片和文件会显示在这里"));
    }
    const bool session = settings.value("history/mode", "persistent").toString() == "session";
    const bool failed = !model->error.isEmpty();
    const bool slow = !failed && model->savingSlowly();
    status->setText(failed ? (model->writable ? QStringLiteral("保存失败") : QStringLiteral("读取失败")) : QStringLiteral("正在保存…"));
    status->setToolTip(model->error);
    status->setVisible(failed || slow);
    retry->setText(model->writable ? QStringLiteral("重试保存") : QStringLiteral("重试读取"));
    retry->setVisible(failed);
    sessionMode->setVisible(session);
    resume->setVisible(clipboard->paused && !showPause);
    footer->setVisible(session || failed || slow || (clipboard->paused && !showPause));
    setToolTip(clipboard->paused ? QStringLiteral("侧影 · 记录已暂停 · 单击打开") : QStringLiteral("侧影 · 单击展开"));
    dockStrip->setToolTip(toolTip());
    const int notice = model->nextPendingNoticeMs();
    if (notice >= 0) pendingNoticeTimer.start(qMax(1, notice)); else pendingNoticeTimer.stop();
}
void MainWindow::positionOverlays() {
    const int available = qMax(40, panel->width() - 48);
    feedback->setFixedWidth(qMin(available, feedback->fontMetrics().horizontalAdvance(feedback->text()) + 44)); feedback->adjustSize();
    feedback->move((panel->width() - feedback->width()) / 2, qMax(0, panel->height() - feedback->height() - 28)); feedback->raise();
    undo->adjustSize(); undo->move((panel->width() - undo->width()) / 2, qMax(0, panel->height() - undo->height() - 76)); undo->raise();
}
void MainWindow::showFeedback(const QString &message) { feedback->setTextFormat(Qt::PlainText); feedback->setAttribute(Qt::WA_TransparentForMouseEvents); feedback->setText(message); positionOverlays(); feedback->show(); feedbackTimer.start(message == QStringLiteral("已复制") ? 1000 : 3000); }
void MainWindow::pauseRecording() {
    clipboard->paused = !clipboard->paused; AppSettings::createSettings().setValue("history/paused", clipboard->paused); tray->refresh(); refreshState(); previewAppearance(themeMode, panelWidth);
}
void MainWindow::queueSave(bool clearBoundary) {
    clearPending |= clearBoundary;
    if (!model->ready || !model->writable) return;
    if (clearBoundary) { saveTimer.stop(); saveNow(); } else saveTimer.start();
}
void MainWindow::saveNow() {
    if (!model->ready || !model->writable) return;
    saveTimer.stop(); persistence->save(model->snapshot(), model->revision, model->generation, model->protectedFiles(), clearPending); clearPending = false;
}
void MainWindow::withImage(const QString &id, std::function<void(QImage)> action)
{
    const auto *entry = model->find(id);
    if (!entry) return;
    if (!entry->image.isNull()) { action(entry->image); return; }
    const QString key = entry->imageFile;
    if (const auto *cached = imageCache().object("original:" + key)) { action(*cached); return; }
    const auto request = ++imageRequest;
    ++operationHolds;
    showFeedback(QStringLiteral("正在读取原图…"));
    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(persistence, &HistoryPersistence::imageReady, this,
        [this, id, key, request, action, connection](const QString &receivedId, quint64 token, const QImage &image) {
            if (receivedId != id || request != token) return;
            disconnect(*connection);
            --operationHolds;
            if (!model->find(id)) return;
            if (image.isNull()) { showFeedback(QStringLiteral("原图无法读取，请打开详情重试。")); return; }
            if (auto *entry = model->find(id)) entry->error.clear();
            cacheImage("original:" + key, image);
            action(image);
        });
    persistence->readImage(id, key, request);
}
void MainWindow::copyEntry(const QString &id, bool plainOnly)
{
    const auto *entry = model->find(id);
    if (!entry) return;
    const auto snapshot = *entry;
    auto complete = [this, id, plainOnly, snapshot](const QImage &image) mutable {
        if (!model->find(id)) return;
        auto payload = snapshot;
        if (!image.isNull()) payload.image = image;
        if (!clipboard->copy(payload, plainOnly)) { showFeedback(QStringLiteral("未能复制，请重试。")); return; }
        model->use(id); showFeedback(QStringLiteral("已复制"));
    };
    if (entry->type == ContentType::Image) withImage(id, complete); else complete({});
}
void MainWindow::showDetail(const QString &id) { if (!id.isEmpty()) detail->openEntry(id); }
void MainWindow::showEntryMenu(const QString &id, QPoint pos)
{
    const auto *entry = model->find(id); if (!entry) return;
    QMenu menu(detail->isActiveWindow() ? static_cast<QWidget *>(detail) : this);
    menu.addAction(QStringLiteral("预览"), this, [this, id] { showDetail(id); });
    menu.addAction(QStringLiteral("复制"), this, [this, id] { copyEntry(id); });
    if (entry->type == ContentType::Html) menu.addAction(QStringLiteral("复制为文本"), this, [this, id] { copyEntry(id, true); });
    if (entry->type == ContentType::Image) menu.addAction(QStringLiteral("另存为…"), this, [this, id] {
        withImage(id, [this](const QImage &image) {
            auto *owner = detail->isActiveWindow() ? static_cast<QWidget *>(detail) : this;
            const QPointer<QWidget> source = owner;
            ++operationHolds;
            FileSaver::chooseAndSave(owner, image, [this, source](const QString &path, const QString &error) {
                --operationHolds;
                const auto message = !path.isEmpty() ? QStringLiteral("已保存到 %1\n%2").arg(path, error) : error;
                if (message.isEmpty()) return;
                if (auto *viewer = qobject_cast<HistoryDetail *>(source.data())) {
                    if (!path.isEmpty()) viewer->showSavedFile(path, error); else viewer->showResult(message);
                } else if (!path.isEmpty()) {
                    feedback->setTextFormat(Qt::RichText); feedback->setAttribute(Qt::WA_TransparentForMouseEvents, false);
                    feedback->setText(QStringLiteral("已保存到 %1<br>%2<br><a href=\"%3\">打开文件夹</a>").arg(path.toHtmlEscaped(), error.toHtmlEscaped(), QUrl::fromLocalFile(QFileInfo(path).absolutePath()).toString().toHtmlEscaped()));
                    positionOverlays(); feedback->show(); feedbackTimer.start(8000);
                } else showFeedback(message);
            });
        });
    });
    menu.addSeparator();
    menu.addAction(entry->favorite ? QStringLiteral("取消收藏") : QStringLiteral("收藏"), this, [this, id] { model->favorite(id); });
    if (!entry->persistent) {
        auto *keep = menu.addAction(QStringLiteral("保留记录"), this, [this, id] { model->promote(id); });
        keep->setToolTip(QStringLiteral("退出后仍保留这条记录"));
    }
    menu.addSeparator(); menu.addAction(QStringLiteral("删除"), this, [this, id] { model->remove(id); });
    menu.exec(pos.isNull() ? QCursor::pos() : pos);
}
void MainWindow::clearHistory()
{
    if (!model->ready || !model->writable) { showFeedback(QStringLiteral("暂时无法清空历史，请先重试读取。")); return; }
    // Capture the exact IDs at the start, so clipboard changes during confirmation are not deleted.
    const auto snapshot = model->snapshot();
    int ordinaryPersistent = 0, ordinarySession = 0, favorites = 0;
    for (const auto &entry : snapshot) { if (entry.favorite) ++favorites; else if (entry.persistent) ++ordinaryPersistent; else ++ordinarySession; }
    QWidget *owner = this;
    for (auto *window : QApplication::topLevelWidgets()) if (qobject_cast<SettingsDialog *>(window) && window->isVisible()) owner = window;
    QMessageBox box(QMessageBox::Question, QStringLiteral("清空历史"),
        QStringLiteral("清空 %1 条历史记录？\n原始文件和剪贴板中的内容不受影响。").arg(ordinaryPersistent + ordinarySession), QMessageBox::NoButton, owner);
    auto *include = new QCheckBox(QStringLiteral("同时清空收藏（%1 条）").arg(favorites), &box); box.setCheckBox(include);
    auto *clear = box.addButton(QStringLiteral("清空"), QMessageBox::DestructiveRole);
    auto *cancel = box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole); box.setDefaultButton(cancel);
    box.exec(); if (box.clickedButton() != clear) return;
    QStringList ids;
    for (const auto &entry : snapshot) if (!entry.favorite || include->isChecked()) ids << entry.id;
    model->clearIds(ids); imageCache().clear(); showFeedback(QStringLiteral("已清空"));
}
void MainWindow::toggleSearch()
{
    if (docked) showPanel(true);
    if (currentPage == SidebarPage::Applications) { launcher->focusSearch(); return; }
    searchButton->setChecked(true); searchArea->show(); search->setFocus(); search->selectAll();
}
void MainWindow::resetFilter()
{
    searchTimer.stop();
    { QSignalBlocker a(search), b(type), c(onlyFavorites); search->clear(); type->setCurrentIndex(0); onlyFavorites->setChecked(false); }
    if (searchClearAction) searchClearAction->setVisible(false);
    if (typeChipGroup) {
        if (auto *btn = typeChipGroup->button(0)) { QSignalBlocker b(typeChipGroup); btn->setChecked(true); }
    }
    if (favChip) {
        { QSignalBlocker b(favChip); favChip->setChecked(false); }
        const auto palette = ThemeManager::paletteForMode(themeMode);
        favChip->setIcon(tintedIcon("favorite", palette.secondaryText, devicePixelRatioF(), 12));
    }
    model->filter({}, 0, false); refreshState();
}
bool MainWindow::escapeSearch()
{
    if (currentPage == SidebarPage::Applications) return launcher->escapeSearch();
    if (!searchArea->isVisible()) return false;
    if (!search->text().isEmpty() || type->currentIndex() || onlyFavorites->isChecked()) resetFilter();
    else { searchButton->setChecked(false); searchArea->hide(); list->setFocus(); }
    return true;
}
QRect MainWindow::workArea() const
{
    const auto settings = AppSettings::createSettings();
    const auto name = settings.value("dock/screen").toString();
    for (auto *screen : QApplication::screens()) if (screen->name() == name) return screen->availableGeometry();
    if (windowHandle() && windowHandle()->screen()) return windowHandle()->screen()->availableGeometry();
    return activeWorkArea();
}
QRect MainWindow::expandedRect() const
{
    const auto area = workArea();
    const int width = qMin(panelWidth, area.width() - 24), height = qMax(1, area.height() - 24);
    const bool left = AppSettings::createSettings().value("dock/side", "right").toString() == "left";
    const QRect panelRect(left ? area.left() + 12 : area.right() - width - 11, area.top() + 12, width, height);
    return panelRect.adjusted(-kPanelShadowMargin, -kPanelShadowMargin, kPanelShadowMargin, kPanelShadowMargin);
}
QRect MainWindow::stripRect() const
{
    const auto settings = AppSettings::createSettings(); const auto area = workArea();
    const int width = qBound(4, settings.value(AppSettings::kDockStripWidth, 6).toInt(), 20);
    const int height = qMin(qBound(40, settings.value(AppSettings::kDockStripHeight, 64).toInt(), 140), qMax(1, area.height() - 16));
    int top = settings.value(AppSettings::kDockStripTop, area.center().y() - height / 2).toInt();
    if (top == AppSettings::kDefaultDockStripTop) top = area.center().y() - height / 2;
    if (settings.contains("dock/topFraction")) top = area.top() + int(settings.value("dock/topFraction").toDouble() * qMax(1, area.height() - height));
    top = qBound(area.top() + 8, top, qMax(area.top() + 8, area.bottom() - height - 7));
    const bool left = settings.value("dock/side", "right").toString() == "left";
    return QRect(left ? area.left() + 12 : area.right() - width - 11, top, width, height);
}
void MainWindow::applyGeometry(const QRect &rect, bool animated)
{
    Q_UNUSED(rect);
    animation->stop();
#ifdef Q_OS_WIN
    BOOL animations = TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0); if (!animations) animated = false;
#endif
    const bool reuseFrame = motionLayer->isVisible() && motionBounds == expandedRect();
    prepareMotionGeometry();
    const qreal target = docked ? 0.0 : 1.0;
    if (!animated || qFuzzyCompare(progress + 1, target + 1)) { setRevealProgress(target); finishMotion(); return; }
    if (!reuseFrame) {
        // Keep one device-pixel-ratio-aware frame in memory; image cards and
        // text layouts are not repainted for each animation tick.
        panel->move(kPanelShadowMargin, kPanelShadowMargin);
        motionLayer->hide();
        panel->show(); panel->setUpdatesEnabled(true); panel->ensurePolished(); panel->layout()->activate();
        motionLayer->setPixmap(centralWidget()->grab());
    }
    panel->show(); panel->setUpdatesEnabled(false);
    motionLayer->show(); motionLayer->raise(); setRevealProgress(progress);
    dockStrip->hide(); show();
    animation->setDuration(qMax(1, qRound(180 * qAbs(target - progress))));
    animation->setStartValue(progress); animation->setEndValue(target); animation->start();
}
void MainWindow::prepareMotionGeometry()
{
    // Resolve the native host and layout once. The host never resizes or moves
    // beyond a display edge during a frame.
    motionBounds = expandedRect();
    motionLeft = AppSettings::createSettings().value("dock/side", "right").toString() == "left";
    if (geometry() != motionBounds) setGeometry(motionBounds);
    const QSize panelSize(qMax(1, motionBounds.width() - kPanelShadowMargin * 2), qMax(1, motionBounds.height() - kPanelShadowMargin * 2));
    if (panel->size() != panelSize) panel->setFixedSize(panelSize);
    if (!motionLayer->isVisible()) panel->move(kPanelShadowMargin, kPanelShadowMargin);
    motionLayer->setFixedSize(motionBounds.size());
}
void MainWindow::setRevealProgress(qreal value)
{
    progress = qBound(0.0, value, 1.0);
    const int width = motionBounds.width();
    const int visibleWidth = qBound(1, qRound(width * progress), qMax(1, width));
    const int offset = motionLeft ? visibleWidth - width : width - visibleWidth;
    panel->move(kPanelShadowMargin + offset, kPanelShadowMargin); motionLayer->move(offset, 0);
    if (visibleWidth == width) clearMask();
    else {
        // The concealed area is also removed from the native hit-test region.
        const QRegion visible(QRect(motionLeft ? 0 : width - visibleWidth, 0, visibleWidth, motionBounds.height()));
        if (mask() != visible) setMask(visible);
    }
}
void MainWindow::finishMotion()
{
    motionPointerHeld = false;
    motionLayer->hide(); motionLayer->clear();
    if (docked) {
        hide(); clearMask(); panel->move(kPanelShadowMargin, kPanelShadowMargin); panel->setUpdatesEnabled(true);
        dockStrip->setGeometry(stripRect()); dockStrip->show();
        resetFilter(); searchButton->setChecked(false); searchArea->hide();
    } else {
        clearMask(); dockStrip->hide(); panel->move(kPanelShadowMargin, kPanelShadowMargin); panel->setUpdatesEnabled(true); panel->show();
    }
    if (centralWidget()) centralWidget()->update();
}
void MainWindow::showPanel(bool keyboard)
{
    if (capturing) return;
    ++interactionEpoch;
    hideTimer.stop(); hoverTimer.stop(); keyboardSession = keyboard;
    if (docked && progress == 0 && currentPage == SidebarPage::Clipboard) model->reorderIfNeeded();
    docked = false;
    if (currentPage == SidebarPage::Clipboard) restoreHistoryViewport();
    applyGeometry(expandedRect(), true);
    show(); raise(); if (keyboard) { activateWindow(); focusCurrentPage(); }
}
void MainWindow::activateFromSecondInstance() { showPanel(true); }
void MainWindow::dockPanel(bool animated)
{
    if (docked || capturing) return;
    ++interactionEpoch;
    if (currentPage == SidebarPage::Clipboard) captureHistoryViewport();
    hideTimer.stop(); hoverTimer.stop(); keyboardSession = false;
    docked = true;
    applyGeometry(stripRect(), animated);
}
bool MainWindow::hasTransientWindow() const
{
    if (QApplication::activePopupWidget() || QApplication::activeModalWidget() || detail->isVisible()) return true;
    for (auto *window : QApplication::topLevelWidgets())
        if (qobject_cast<SettingsDialog *>(window) && window->isVisible()) return true;
    return false;
}
bool MainWindow::holdOpen() const
{
    if (pinned || capturing || capture->busy() || dragging || motionPointerHeld || operationHolds || hasTransientWindow()) return true;
    if (currentPage == SidebarPage::Applications && launcher->holdsOpen()) return true;
    return isActiveWindow() && (keyboardSession || (currentPage == SidebarPage::Clipboard && search->hasFocus()));
}
void MainWindow::considerHide()
{
    if (docked || capturing) return;
    if (holdOpen() || geometry().contains(QCursor::pos()) || !AppSettings::createSettings().value("dock/autoHide", true).toBool()) { hideTimer.stop(); return; }
    if (!hideTimer.isActive()) hideTimer.start(AppSettings::normalizeAutoDockDelay(AppSettings::createSettings().value(AppSettings::kAutoDockDelayMs, 650).toInt()));
}
void MainWindow::enterEvent(QEnterEvent *event) { hideTimer.stop(); if (docked && !capturing && animation->state() == QAbstractAnimation::Running) showPanel(false); QMainWindow::enterEvent(event); }
void MainWindow::leaveEvent(QEvent *event) { hoverTimer.stop(); considerHide(); QMainWindow::leaveEvent(event); }
void MainWindow::mousePressEvent(QMouseEvent *event) {
    if (docked && event->button() == Qt::RightButton) { tray->menu()->popup(event->globalPosition().toPoint()); return; }
    if (docked && event->button() == Qt::LeftButton) { stripPressed = true; dragStart = event->globalPosition().toPoint(); dragOffset = event->pos(); hoverTimer.stop(); return; }
    QMainWindow::mousePressEvent(event);
}
void MainWindow::mouseMoveEvent(QMouseEvent *event) {
    if (stripPressed && docked && AppSettings::createSettings().value(AppSettings::kDockStripAllowDrag, true).toBool()) {
        if (!dragging && (event->globalPosition().toPoint() - dragStart).manhattanLength() >= QApplication::startDragDistance()) dragging = true;
        if (dragging) {
            auto *screen = QApplication::screenAt(event->globalPosition().toPoint());
            if (screen) AppSettings::createSettings().setValue("dock/screen", screen->name());
            const auto area = workArea(); auto rect = stripRect();
            rect.moveTop(qBound(area.top() + 8, event->globalPosition().toPoint().y() - dragOffset.y(), area.bottom() - rect.height() - 7)); dockStrip->setGeometry(rect);
        }
        return;
    }
    QMainWindow::mouseMoveEvent(event);
}
void MainWindow::mouseReleaseEvent(QMouseEvent *event) {
    if (stripPressed && event->button() == Qt::LeftButton) {
        stripPressed = false;
        if (dragging) {
            dragging = false; const auto area = workArea(); auto settings = AppSettings::createSettings(); settings.setValue(AppSettings::kDockStripTop, dockStrip->y()); settings.setValue("dock/topFraction", qreal(dockStrip->y() - area.top()) / qMax(1, area.height() - dockStrip->height()));
        } else showPanel(true);
        return;
    }
    QMainWindow::mouseReleaseEvent(event);
}
bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    auto *eventWidget = qobject_cast<QWidget *>(watched);
    const bool inPanelWindow = eventWidget && eventWidget->window() == this;
    if (inPanelWindow && (event->type() == QEvent::FocusIn || event->type() == QEvent::MouseButtonPress)
        && (qobject_cast<QToolButton *>(eventWidget) || qobject_cast<QPushButton *>(eventWidget))) {
        const auto reason = event->type() == QEvent::FocusIn
            ? static_cast<QFocusEvent *>(event)->reason() : Qt::MouseFocusReason;
        const bool keyboard = reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason || reason == Qt::ShortcutFocusReason;
        if (eventWidget->property("keyboardFocus").toBool() != keyboard) {
            eventWidget->setProperty("keyboardFocus", keyboard);
            eventWidget->style()->unpolish(eventWidget);
            eventWidget->style()->polish(eventWidget);
            eventWidget->update();
        }
    }
    const bool inSiloWindow = eventWidget && (inPanelWindow || isAncestorOf(eventWidget)
        || qobject_cast<SettingsDialog *>(eventWidget->window()) || QApplication::activePopupWidget());
    if ((inSiloWindow && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::KeyPress
            || event->type() == QEvent::Wheel || event->type() == QEvent::DragEnter || event->type() == QEvent::InputMethod))
        || event->type() == QEvent::Shortcut) ++interactionEpoch;
    if (inPanelWindow && animation->state() == QAbstractAnimation::Running) {
        if (event->type() == QEvent::MouseButtonPress) {
            // Keep the control under the pointer still until release. Normal Qt
            // mouse events continue to reach it; no synthetic clicks are sent.
            animation->stop(); docked = false; motionPointerHeld = true;
            motionLayer->hide(); motionLayer->clear(); panel->setUpdatesEnabled(true);
            hideTimer.stop();
        } else if (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride || event->type() == QEvent::Wheel) {
            animation->stop(); docked = false; setRevealProgress(1); finishMotion();
        }
    }
    if (motionPointerHeld && watched == this && event->type() == QEvent::WindowDeactivate) {
        setRevealProgress(1); finishMotion();
    }
    if (motionPointerHeld && event->type() == QEvent::MouseButtonRelease) {
        motionPointerHeld = false;
        QTimer::singleShot(0, this, [this] {
            if (!docked && animation->state() != QAbstractAnimation::Running) { setRevealProgress(1); finishMotion(); }
        });
    }
    if (watched == panel && event->type() == QEvent::Resize) QTimer::singleShot(0, this, &MainWindow::positionOverlays);
    if (watched == dockStrip) {
        if (event->type() == QEvent::Enter) { if (!capturing) hoverTimer.start(); }
        else if (event->type() == QEvent::Leave) hoverTimer.stop();
        else if (event->type() == QEvent::MouseButtonPress) { mousePressEvent(static_cast<QMouseEvent *>(event)); return true; }
        else if (event->type() == QEvent::MouseMove) { mouseMoveEvent(static_cast<QMouseEvent *>(event)); return true; }
        else if (event->type() == QEvent::MouseButtonRelease) { mouseReleaseEvent(static_cast<QMouseEvent *>(event)); return true; }
    }
    if (inPanelWindow && event->type() == QEvent::MouseMove) keyboardSession = false;
    if (event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape && (watched == search || watched == list
            || (inPanelWindow && currentPage == SidebarPage::Applications
                && (eventWidget == launcher || launcher->isAncestorOf(eventWidget))))) {
            if (!escapeSearch()) dockPanel(); return true;
        }
        if (watched == list) {
            const auto id = model->idAt(list->currentIndex());
            if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) { copyEntry(id); return true; }
            if (key->key() == Qt::Key_Space) { showDetail(id); return true; }
            if (key->key() == Qt::Key_Delete) { model->remove(id); return true; }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}
void MainWindow::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) { if (!escapeSearch()) dockPanel(); event->accept(); return; }
    QMainWindow::keyPressEvent(event);
}
void MainWindow::closeEvent(QCloseEvent *event) { if (exiting) event->accept(); else { event->ignore(); requestExit(); } }
bool MainWindow::drainSaves(int timeoutMs)
{
    if (model->hasPendingChanges() || clearPending) saveNow();
    QElapsedTimer timer; timer.start();
    while (!persistence->savesIdle() && timer.elapsed() < timeoutMs) {
        QEventLoop loop; QTimer::singleShot(20, &loop, &QEventLoop::quit); loop.exec();
    }
    return persistence->savesIdle() && !model->hasPendingChanges() && model->unsavedCount() == 0;
}
void MainWindow::requestExit()
{
    if (exiting) return;
    exiting = true; clipboard->paused = true;
    bool historySaved = true, applicationsSaved = true;
    auto flushAll = [this, &historySaved, &applicationsSaved] {
        historySaved = drainSaves(2000); applicationsSaved = launcher->flush(1500);
        return historySaved && applicationsSaved;
    };
    bool saved = flushAll();
    const bool settingsDraft = tray->hasSettingsDraft();
    QWidget *owner = QApplication::activeWindow();
    if (!owner || owner == dockStrip) owner = this;
    QStringList risks;
    if (!historySaved) risks << (model->unsavedCount()
        ? QStringLiteral("还有 %1 条记录未保存，直接退出可能会丢失。").arg(model->unsavedCount())
        : QStringLiteral("最近的历史记录更改尚未保存。"));
    if (!applicationsSaved) risks << QStringLiteral("应用列表的更改尚未保存。");
    if (settingsDraft) risks << QStringLiteral("直接退出会放弃尚未应用的设置。");
    int sessionCount = 0;
    for (const auto &entry : model->snapshot()) {
        if (!entry.persistent) ++sessionCount;
    }
    ExitDialog dialog(owner, risks, sessionCount, settingsDraft, saved);
    const int choice = dialog.exec();
    if (choice == ExitDialog::SaveAndQuit) {
        if (settingsDraft && !tray->applySettingsDraft()) {
            exiting = false; refreshSettings(); tray->focusSettings(); return;
        }
        if (!flushAll()) {
            exiting = false; refreshSettings();
            showFeedback(QStringLiteral("仍然无法保存，暂未退出。请稍后重试。"));
            return;
        }
    } else if (choice != ExitDialog::Quit) {
        exiting = false; refreshSettings();
        if (settingsDraft) tray->focusSettings();
        return;
    }
    hideTimer.stop(); hoverTimer.stop(); animation->stop(); dockStrip->hide();
    QCoreApplication::exit(0);
}
