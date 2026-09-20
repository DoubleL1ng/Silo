#include "MainWindow.h"
#include "AppSettings.h"
#include "FileSaver.h"
#include "HistoryItemDelegate.h"
#include "HistoryStore.h"
#include "ThemeManager.h"
#include "TrayIcon.h"
#include "CaptureTool.h"
#include <QApplication>
#include <QScreen>
#include <QCursor>
#include <QClipboard>
#include <QCryptographicHash>
#include <QMimeData>
#include <QDateTime>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDesktopServices>
#include <QEasingCurve>
#include <QByteArrayView>
#include <QFile>
#include <QFontMetrics>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>
#include <QSettings>
#include <QSvgRenderer>
#include <QToolButton>
#include <QUrl>
#include <QWindow>

namespace {
constexpr qint64 kClipboardDuplicateWindowMs = 500;
constexpr int kSidebarVerticalMargin = 10;
constexpr int kSidebarPreferredTopOffset = 50;

int sidebarExpandedTop(const QRect &screenGeometry, int panelHeight)
{
    const int minTop = screenGeometry.top() + kSidebarVerticalMargin;
    const int maxTop = screenGeometry.bottom() - panelHeight + 1 - kSidebarVerticalMargin;
    return qBound(minTop, screenGeometry.top() + kSidebarPreferredTopOffset, maxTop);
}

QRect resolveAvailableGeometry(const QWidget *widget)
{
    if (widget) {
        if (QWindow *window = widget->windowHandle(); window && window->screen()) {
            return window->screen()->availableGeometry();
        }

        if (QScreen *screen = QApplication::screenAt(widget->frameGeometry().center())) {
            return screen->availableGeometry();
        }
    }

    if (QScreen *screen = QApplication::screenAt(QCursor::pos())) {
        return screen->availableGeometry();
    }

    if (QScreen *screen = QApplication::primaryScreen()) {
        return screen->availableGeometry();
    }

    return QRect();
}

QString normalizeThemeModeValue(QString mode)
{
    return ThemeManager::normalizedMode(mode);
}

QIcon loadThemeAwareSvgIcon(const QString &resourcePath, const QColor &color)
{
    QFile file(resourcePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return QIcon(resourcePath);
    }

    QByteArray svgData = file.readAll();
    svgData.replace("currentColor", color.name(QColor::HexRgb).toUtf8());

    QSvgRenderer renderer(svgData);
    if (!renderer.isValid()) {
        return QIcon(resourcePath);
    }

    QIcon icon;
    const QList<int> sizes = {14, 16, 18, 20, 24};
    for (const int size : sizes) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        renderer.render(&painter, QRectF(0, 0, size, size));
        painter.end();
        icon.addPixmap(pixmap);
    }

    return icon;
}

QString normalizeTextForClipboardSignature(QString text)
{
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return text.trimmed();
}

QString clipboardSignatureForPixmap(const QPixmap &pixmap)
{
    if (pixmap.isNull()) {
        return QString();
    }

    QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
    if (image.isNull()) {
        return QString();
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArrayView(reinterpret_cast<const char *>(image.constBits()),
                                image.sizeInBytes()));
    return QStringLiteral("img:%1:%2x%3")
        .arg(QString::fromLatin1(hash.result().toHex()))
        .arg(image.width())
        .arg(image.height());
}

void resetTopActionButtonVisual(QToolButton *button)
{
    if (!button) {
        return;
    }

    button->setDown(false);
    button->clearFocus();

    QEvent leaveEvent(QEvent::Leave);
    QApplication::sendEvent(button, &leaveEvent);

    button->update();
}
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), isDocked(false), normalWidth(280), ignoreClipboardChange(false)
{
    captureTool = new CaptureTool(this);
    tray = new TrayIcon(this); 
    tray->setCaptureTool(captureTool); 
    connect(tray, &TrayIcon::settingsUpdated, this, &MainWindow::onSettingsUpdated);
    connect(tray, &TrayIcon::clearHistoryRequested, this, &MainWindow::clearClipboardHistory);
    connect(tray,
        &TrayIcon::settingsDialogVisibilityChanged,
        this,
        &MainWindow::onSettingsDialogVisibilityChanged);
    connect(tray, &TrayIcon::trayLeftClicked, this, &MainWindow::onTrayLeftClicked);
    connect(captureTool,
        &CaptureTool::regionCaptureStateChanged,
        this,
        &MainWindow::onRegionCaptureStateChanged);
    connect(captureTool,
        &CaptureTool::previewDialogStateChanged,
        this,
        &MainWindow::onPreviewDialogStateChanged);

    dockTriggerWidth = AppSettings::kDockTriggerWidth;
    dockTriggerHeight = AppSettings::kDockTriggerHeight;
    rightMargin = AppSettings::kSidebarRightMargin;
    {
        const QSettings settings = AppSettings::createSettings();
        sidebarPinned =
            settings.value(AppSettings::kSidebarPinned, AppSettings::kDefaultSidebarPinned).toBool();
        themeMode = normalizeThemeModeValue(
            settings.value(AppSettings::kThemeMode, AppSettings::kDefaultThemeMode).toString());
        dockStripTop =
            settings.value(AppSettings::kDockStripTop, AppSettings::kDefaultDockStripTop).toInt();
    }
    
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground);
    
    const QRect screenGeometry = resolveAvailableGeometry(this);
    if (screenGeometry.isValid()) {
        const int sidebarHeight = qMax(320, screenGeometry.height() - 100);
        const int x = screenGeometry.right() - rightMargin - normalWidth + 1;
        const int y = sidebarExpandedTop(screenGeometry, sidebarHeight);
        setGeometry(x, y, normalWidth, sidebarHeight);
    }

    setMinimumWidth(0);
    setMaximumWidth(QWIDGETSIZE_MAX);
    setFixedWidth(normalWidth);

    setupUI();
    updatePinnedUi();

    animation = new QPropertyAnimation(this, "geometry", this);
    animation->setDuration(AppSettings::kSidebarAnimationDurationMs);
    animation->setEasingCurve(QEasingCurve::InOutCubic);
    connect(animation, &QPropertyAnimation::finished, this, [this]() {
        setDockContentVisible(!isDocked);
        updateDockMask();
        if (!isDocked) {
            relayoutHistoryItems();
        }
    });
    
    hoverRevealTimer = new QTimer(this);
    hoverRevealTimer->setSingleShot(true);
    connect(hoverRevealTimer, &QTimer::timeout, this, [this]() {
        if (shouldSuppressSidebar() || sidebarPinned || !isDocked) {
            return;
        }
        if (geometry().contains(QCursor::pos())) {
            expandSidebar(true);
        }
    });

    leaveDockTimer = new QTimer(this);
    leaveDockTimer->setSingleShot(true);
    connect(leaveDockTimer, &QTimer::timeout, this, [this]() {
        if (shouldSuppressSidebar() || sidebarPinned || trayRevealHoldActive || isDocked) {
            return;
        }
        if (!geometry().contains(QCursor::pos())) {
            dockSidebar(false);
        }
    });

    edgeTimer = new QTimer(this);
    connect(edgeTimer, &QTimer::timeout, this, &MainWindow::checkEdgeDocking);
    edgeTimer->start(AppSettings::kEdgeCheckIntervalMs);

    trayRevealHoldTimer = new QTimer(this);
    trayRevealHoldTimer->setSingleShot(true);
    connect(trayRevealHoldTimer, &QTimer::timeout, this, [this]() {
        trayRevealHoldActive = false;
        if (shouldSuppressSidebar() || isDocked || sidebarPinned) {
            return;
        }
        if (!geometry().contains(QCursor::pos()) && leaveDockTimer) {
            leaveDockTimer->start(autoDockDelayMs());
        }
    });

    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, &MainWindow::onClipboardChanged);

    loadHistory();
}

MainWindow::~MainWindow() {}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);

    relayoutHistoryItems();

    if (!startupHoldApplied && !shouldSuppressSidebar()) {
        startupHoldApplied = true;
        revealSidebarWithHold();
    }
}

void MainWindow::setupUI()
{
    centralWidget = new QWidget(this);
    centralWidget->setObjectName("centralWidget");
    centralWidget->setStyleSheet(QString());

    auto *shadow = new QGraphicsDropShadowEffect(centralWidget);
    shadow->setBlurRadius(22);
    shadow->setOffset(-2, 0);
    shadow->setColor(QColor(0, 0, 0, 120));
    centralWidget->setGraphicsEffect(shadow);

    mainLayout = new QVBoxLayout(centralWidget);
    mainLayout->setContentsMargins(14, 12, 14, 14);
    mainLayout->setSpacing(8);

    QHBoxLayout *topBarLayout = new QHBoxLayout();
    topBarLayout->setContentsMargins(0, 0, 0, 0);
    topBarLayout->setSpacing(4);

    QLabel *titleLabel = new QLabel(QStringLiteral("\u4fa7\u5f71"), centralWidget);
    titleLabel->setObjectName("appTitle");
    topBarLayout->addWidget(titleLabel);
    topBarLayout->addStretch();

    githubButton = new QToolButton(this);
    githubButton->setObjectName("topActionButton");
    githubButton->setIconSize(QSize(14, 14));
    githubButton->setToolTip(QStringLiteral("\u6253\u5f00 GitHub"));
    githubButton->setCursor(Qt::PointingHandCursor);
    connect(githubButton, &QToolButton::clicked, this, &MainWindow::onOpenGitHub);

    themeToggleButton = new QToolButton(this);
    themeToggleButton->setObjectName("topActionButton");
    themeToggleButton->setText(QString());
    themeToggleButton->setIconSize(QSize(14, 14));
    themeToggleButton->setToolTip(QStringLiteral("\u5207\u6362\u4e3b\u9898"));
    themeToggleButton->setCursor(Qt::PointingHandCursor);
    connect(themeToggleButton, &QToolButton::clicked, this, &MainWindow::onToggleTheme);

    pinButton = new QToolButton(this);
    pinButton->setObjectName("topActionButton");
    pinButton->setCheckable(true);
    pinButton->setText(QString());
    pinButton->setIcon(QIcon(QStringLiteral(":/icons/pin.svg")));
    pinButton->setIconSize(QSize(14, 14));
    pinButton->setCursor(Qt::PointingHandCursor);
    connect(pinButton, &QToolButton::toggled, this, &MainWindow::onTogglePinned);

    settingsButton = new QToolButton(this);
    settingsButton->setObjectName("topActionButton");
    settingsButton->setIconSize(QSize(14, 14));
    settingsButton->setToolTip(QStringLiteral("\u8bbe\u7f6e"));
    settingsButton->setCursor(Qt::PointingHandCursor);
    connect(settingsButton, &QToolButton::clicked, this, &MainWindow::onOpenSettings);

    exitButton = new QToolButton(this);
    exitButton->setObjectName("topActionButton");
    exitButton->setIconSize(QSize(14, 14));
    exitButton->setToolTip(QStringLiteral("\u9000\u51fa"));
    exitButton->setCursor(Qt::PointingHandCursor);
    connect(exitButton, &QToolButton::clicked, this, &MainWindow::onRequestExit);

    topBarLayout->addWidget(githubButton);
    topBarLayout->addWidget(themeToggleButton);
    topBarLayout->addWidget(pinButton);
    topBarLayout->addWidget(settingsButton);
    topBarLayout->addWidget(exitButton);
    mainLayout->addLayout(topBarLayout);

    // 截图按钮行：区域截图为主操作（强调色），全屏截图次之。
    auto *captureRow = new QHBoxLayout();
    captureRow->setContentsMargins(0, 0, 0, 0);
    captureRow->setSpacing(8);

    QPushButton *btnRegion = new QPushButton(QStringLiteral("\u533a\u57df\u622a\u56fe"), centralWidget);
    btnRegion->setObjectName("captureActionButton");
    btnRegion->setProperty("accent", true);
    btnRegion->setCursor(Qt::PointingHandCursor);
    connect(btnRegion, &QPushButton::clicked, this, [this]() {
        const QSettings settings = AppSettings::createSettings();
        const bool hideSidebar =
            settings.value(AppSettings::kHideSidebar, AppSettings::kDefaultHideSidebar).toBool();
        regionCaptureShouldHideSidebar = hideSidebar;

        if (hideSidebar) {
            if (!isDocked) {
                dockSidebar(false);
            }
            QTimer::singleShot(AppSettings::kPreCaptureDelayMs, this, [this]() {
                captureTool->captureRegion();
            });
            return;
        }

        captureTool->captureRegion();
    });
    captureRow->addWidget(btnRegion, 1);

    QPushButton *btnFull = new QPushButton(QStringLiteral("\u5168\u5c4f\u622a\u56fe"), centralWidget);
    btnFull->setObjectName("captureActionButton");
    btnFull->setCursor(Qt::PointingHandCursor);
    connect(btnFull, &QPushButton::clicked, this, [this]() {
        if (!isDocked) {
            dockSidebar(false);
        }
        QTimer::singleShot(AppSettings::kPreCaptureDelayMs, this, [this]() {
            captureTool->captureFullScreen();
        });
    });
    captureRow->addWidget(btnFull, 1);
    mainLayout->addLayout(captureRow);

    QWidget *historyDivider = new QWidget(centralWidget);
    historyDivider->setObjectName("historyDivider");
    historyDivider->setFixedSize(40, 4);
    mainLayout->addSpacing(2);
    mainLayout->addWidget(historyDivider, 0, Qt::AlignHCenter);
    mainLayout->addSpacing(2);

    historyList = new QListWidget(centralWidget);
    historyList->setContextMenuPolicy(Qt::CustomContextMenu); 
    historyList->setMouseTracking(true);
    historyList->setSelectionMode(QAbstractItemView::SingleSelection);
    // 视口边距由主题样式里的 QListWidget padding 提供，避免卡片描边被列表边缘裁切。
    historyDelegate = new HistoryItemDelegate(historyList);
    historyList->setItemDelegate(historyDelegate);
    historyList->installEventFilter(this);
    connect(historyDelegate, &HistoryItemDelegate::favoriteRequested, this,
            [this](const QModelIndex &index) {
                toggleFavorite(historyList->item(index.row()));
            });
    mainLayout->addWidget(historyList, 1);

    connect(historyList, &QListWidget::itemClicked, this, &MainWindow::onItemClicked);
    connect(historyList, &QListWidget::customContextMenuRequested, this, &MainWindow::onCustomContextMenu);

    setCentralWidget(centralWidget);

    connect(captureTool, &CaptureTool::screenshotTaken, this, [this](const QPixmap &pixmap){
        ignoreClipboardChange = true;
        QApplication::clipboard()->setPixmap(pixmap);
        addClipboardItem(pixmap);
        QTimer::singleShot(100, this, [this](){ ignoreClipboardChange = false; });
    });

    applyTheme();
}

int MainWindow::itemTypeOf(const QVariant &data) const
{
    if (data.typeId() == QMetaType::QPixmap) {
        return HistoryItemDelegate::TypeImage;
    }
    if (data.typeId() == QMetaType::QStringList) {
        return HistoryItemDelegate::TypeFiles;
    }
    return HistoryItemDelegate::TypeText;
}

void MainWindow::copyHistoryDataToClipboard(const QVariant &data, int itemType)
{
    ignoreClipboardChange = true;
    QClipboard *clipboard = QApplication::clipboard();
    switch (itemType) {
    case HistoryItemDelegate::TypeImage:
        clipboard->setPixmap(data.value<QPixmap>());
        break;
    case HistoryItemDelegate::TypeFiles: {
        const QStringList paths = data.toStringList();
        QList<QUrl> urls;
        urls.reserve(paths.size());
        for (const QString &path : paths) {
            urls.append(QUrl::fromLocalFile(path));
        }
        auto *mimeData = new QMimeData();
        mimeData->setUrls(urls);
        mimeData->setText(paths.join(QLatin1Char('\n')));
        clipboard->setMimeData(mimeData);
        break;
    }
    case HistoryItemDelegate::TypeHtml: {
        auto *mimeData = new QMimeData();
        const QString html = data.toString();
        mimeData->setData(QStringLiteral("text/html"), html.toUtf8());
        mimeData->setText(HistoryItemDelegate::searchableText(html, HistoryItemDelegate::TypeHtml));
        clipboard->setMimeData(mimeData);
        break;
    }
    default:
        clipboard->setText(data.toString());
        break;
    }
    QTimer::singleShot(100, this, [this]() { ignoreClipboardChange = false; });
}

void MainWindow::setClipboardActiveItem(QListWidgetItem *item)
{
    if (!historyList) {
        return;
    }

    for (int i = 0; i < historyList->count(); ++i) {
        QListWidgetItem *candidate = historyList->item(i);
        const bool shouldActive = candidate == item;
        if (candidate->data(HistoryItemDelegate::ClipboardRole).toBool() != shouldActive) {
            candidate->setData(HistoryItemDelegate::ClipboardRole, shouldActive);
        }
    }
}

void MainWindow::restoreHistoryItem(QListWidgetItem *item)
{
    if (!item || !historyList) {
        return;
    }

    const QVariant data = item->data(HistoryItemDelegate::DataRole);
    const int itemType = item->data(HistoryItemDelegate::TypeRole).toInt();
    copyHistoryDataToClipboard(data, itemType);
    setClipboardActiveItem(item);

    // 收藏按收藏先后排序，点击收藏条目不再挪动位置；普通条目移到收藏区之后。
    const bool favorite = item->data(HistoryItemDelegate::FavoriteRole).toBool();
    const int row = historyList->row(item);
    const int targetRow = favorite ? row : favoriteCount();
    if (row >= 0 && row != targetRow) {
        QListWidgetItem *moved = historyList->takeItem(row);
        historyList->insertItem(targetRow, moved);
        persistHistory();
        relayoutHistoryItems();
    }
    historyList->clearSelection();
}

void MainWindow::onItemClicked(QListWidgetItem *item)
{
    restoreHistoryItem(item);
}

void MainWindow::toggleFavorite(QListWidgetItem *item)
{
    if (!item || !historyList) {
        return;
    }

    const bool nowFavorite = !item->data(HistoryItemDelegate::FavoriteRole).toBool();
    item->setData(HistoryItemDelegate::FavoriteRole, nowFavorite);

    // 维持"收藏在前、普通在后"的分区顺序；新收藏插到收藏区末尾，不打乱已有收藏。
    const int row = historyList->row(item);
    if (row >= 0) {
        QListWidgetItem *moved = historyList->takeItem(row);
        historyList->insertItem(favoriteCount(), moved);
    }

    persistHistory();
    relayoutHistoryItems();
}

int MainWindow::favoriteCount() const
{
    if (!historyList) {
        return 0;
    }

    int count = 0;
    for (int i = 0; i < historyList->count(); ++i) {
        if (historyList->item(i)->data(HistoryItemDelegate::FavoriteRole).toBool()) {
            ++count;
        }
    }
    return count;
}

void MainWindow::persistHistory()
{
    if (historyLoading || !historyList) {
        return;
    }

    QList<HistoryStore::Entry> entries;
    entries.reserve(historyList->count());
    for (int i = 0; i < historyList->count(); ++i) {
        const QListWidgetItem *item = historyList->item(i);
        HistoryStore::Entry entry;
        entry.type = item->data(HistoryItemDelegate::TypeRole).toInt();
        entry.data = item->data(HistoryItemDelegate::DataRole);
        entry.timestamp = item->data(HistoryItemDelegate::TimestampRole).toLongLong();
        entry.favorite = item->data(HistoryItemDelegate::FavoriteRole).toBool();
        entries.append(entry);
    }

    HistoryStore::save(entries);
}

void MainWindow::loadHistory()
{
    const QList<HistoryStore::Entry> entries = HistoryStore::load();
    if (entries.isEmpty()) {
        return;
    }

    historyLoading = true;
    for (const HistoryStore::Entry &entry : entries) {
        QListWidgetItem *item = new QListWidgetItem();
        item->setData(HistoryItemDelegate::DataRole, entry.data);
        item->setData(HistoryItemDelegate::TimestampRole, entry.timestamp);
        item->setData(HistoryItemDelegate::FavoriteRole, entry.favorite);
        item->setData(HistoryItemDelegate::TypeRole, entry.type);
        historyList->insertItem(historyList->count(), item);
    }
    historyLoading = false;

    enforceHistoryLimit();
    relayoutHistoryItems();
}

void MainWindow::removeHistoryRow(int row)
{
    if (row < 0 || !historyList) {
        return;
    }

    delete historyList->takeItem(row);
    persistHistory();
}

void MainWindow::onCustomContextMenu(const QPoint &pos)
{
    QListWidgetItem *item = historyList->itemAt(pos);
    if (!item) return;

    historyList->setCurrentItem(item); 

    const QVariant data = item->data(HistoryItemDelegate::DataRole);
    const int itemType = item->data(HistoryItemDelegate::TypeRole).toInt();
    const bool isFavorite = item->data(HistoryItemDelegate::FavoriteRole).toBool();

    QMenu menu(this);
    QAction *copyAction = menu.addAction(QStringLiteral("\u590d\u5236")); 
    QAction *favoriteAction = menu.addAction(isFavorite ? QStringLiteral("\u53d6\u6d88\u6536\u85cf")
                                                        : QStringLiteral("\u6536\u85cf\u7f6e\u9876"));
    QAction *saveAction = nullptr;
    if (itemType == HistoryItemDelegate::TypeImage) {
        saveAction = menu.addAction(QStringLiteral("\u4fdd\u5b58"));
    }
    menu.addSeparator(); 
    QAction *delAction = menu.addAction(QStringLiteral("\u5220\u9664")); 
    
    QAction *selected = menu.exec(historyList->mapToGlobal(pos));
    if (selected == copyAction) {
        restoreHistoryItem(item);
    } else if (selected == favoriteAction) {
        toggleFavorite(item);
    } else if (saveAction && selected == saveAction) {
        const QPixmap pixmap = data.value<QPixmap>();
        QString savedPath;
        QString errorText;
        if (FileSaver::savePixmapToConfiguredPath(pixmap, &savedPath, &errorText)) {
            QMessageBox::information(this,
                                     QStringLiteral("\u4fdd\u5b58\u6210\u529f"),
                                     QStringLiteral("\u5df2\u4fdd\u5b58\u5230\uff1a\n%1")
                                         .arg(QDir::toNativeSeparators(savedPath)));
        } else {
            QMessageBox::warning(this,
                                 QStringLiteral("\u4fdd\u5b58\u5931\u8d25"),
                                 errorText.isEmpty()
                                     ? QStringLiteral("\u65e0\u6cd5\u4fdd\u5b58\u56fe\u7247\u6587\u4ef6\u3002")
                                     : errorText);
        }
    } else if (selected == delAction) {
        removeHistoryRow(historyList->row(item));
    }
}

void MainWindow::onClipboardChanged()
{
    if (ignoreClipboardChange) return;

    const QMimeData *mimeData = QApplication::clipboard()->mimeData();
    if (!mimeData) return;

    QVariant data;
    QString signature;
    int itemType = HistoryItemDelegate::TypeText;

    if (mimeData->hasImage()) {
        QPixmap pix = qvariant_cast<QPixmap>(mimeData->imageData());
        if (pix.isNull()) {
            const QImage image = qvariant_cast<QImage>(mimeData->imageData());
            if (!image.isNull()) {
                pix = QPixmap::fromImage(image);
            }
        }

        if (pix.isNull()) {
            return;
        }

        itemType = HistoryItemDelegate::TypeImage;
        data = pix;
        signature = clipboardSignatureForPixmap(pix);
    } else {
        const QList<QUrl> urls = mimeData->urls();
        QStringList localFiles;
        for (const QUrl &url : urls) {
            if (url.isLocalFile()) {
                localFiles.append(url.toLocalFile());
            }
        }

        if (!urls.isEmpty() && localFiles.size() == urls.size()) {
            itemType = HistoryItemDelegate::TypeFiles;
            data = localFiles;
            signature = QStringLiteral("files:%1").arg(localFiles.join(QLatin1Char('|')));
        } else if (mimeData->hasText()) {
            const QString text = normalizeTextForClipboardSignature(mimeData->text());
            if (text.isEmpty()) {
                return;
            }

            itemType = HistoryItemDelegate::TypeText;
            data = text;
            signature = QStringLiteral("txt:%1").arg(text);
        } else if (mimeData->hasHtml()) {
            const QString html = mimeData->html().trimmed();
            if (html.isEmpty()) {
                return;
            }

            itemType = HistoryItemDelegate::TypeHtml;
            data = html;
            signature = QStringLiteral("html:%1").arg(html);
        } else {
            return;
        }
    }

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (!signature.isEmpty() && signature == lastClipboardSignature &&
        lastClipboardChangeAtMs > 0 && nowMs >= lastClipboardChangeAtMs &&
        (nowMs - lastClipboardChangeAtMs) <= kClipboardDuplicateWindowMs) {
        return;
    }

    addClipboardItem(data, itemType);
    if (!signature.isEmpty()) {
        lastClipboardSignature = signature;
        lastClipboardChangeAtMs = nowMs;
    }
}

void MainWindow::addClipboardItem(const QVariant &data, int itemType)
{
    if (!historyList) {
        return;
    }

    if (itemType < 0) {
        itemType = itemTypeOf(data);
    }

    QListWidgetItem *item = new QListWidgetItem();
    item->setData(HistoryItemDelegate::DataRole, data);
    item->setData(HistoryItemDelegate::TimestampRole, QDateTime::currentMSecsSinceEpoch());
    item->setData(HistoryItemDelegate::FavoriteRole, false);
    item->setData(HistoryItemDelegate::TypeRole, itemType);

    // 收藏区之后插入，保持"收藏在前、普通在后"。
    historyList->insertItem(favoriteCount(), item);
    setClipboardActiveItem(item);
    enforceHistoryLimit();
    persistHistory();

    // 宽度相关的 sizeHint 需要在新条目 geometry 定型后重算一次。
    QTimer::singleShot(0, this, [this]() { relayoutHistoryItems(); });
}

void MainWindow::enterEvent(QEnterEvent *event) {
    if (leaveDockTimer) {
        leaveDockTimer->stop();
    }

    if (trayRevealHoldActive && !isDocked && geometry().contains(QCursor::pos())) {
        trayRevealHoldActive = false;
        if (trayRevealHoldTimer) {
            trayRevealHoldTimer->stop();
        }
    }

    if (isDocked && !shouldSuppressSidebar() && !sidebarPinned && hoverRevealTimer) {
        hoverRevealTimer->start(AppSettings::kSidebarExpandDebounceMs);
    }
    QMainWindow::enterEvent(event);
}

void MainWindow::leaveEvent(QEvent *event)
{
    if (hoverRevealTimer) {
        hoverRevealTimer->stop();
    }

    if (!shouldSuppressSidebar() && !isDocked) {
        if (sidebarPinned || trayRevealHoldActive) {
            QMainWindow::leaveEvent(event);
            return;
        }

        if (leaveDockTimer && !geometry().contains(QCursor::pos())) {
            leaveDockTimer->start(autoDockDelayMs());
        }
    }
    QMainWindow::leaveEvent(event);
}

void MainWindow::mousePressEvent(QMouseEvent *event)
{
    if (event && event->button() == Qt::LeftButton && dockDragEnabled && isDocked &&
        dockTriggerRect().contains(event->pos())) {
        dockDragging = true;
        dockDragOffsetY = event->pos().y();

        if (hoverRevealTimer) {
            hoverRevealTimer->stop();
        }
        if (leaveDockTimer) {
            leaveDockTimer->stop();
        }

        event->accept();
        return;
    }

    QMainWindow::mousePressEvent(event);
}

void MainWindow::mouseMoveEvent(QMouseEvent *event)
{
    if (dockDragging && event) {
        const QRect screenGeometry = resolveAvailableGeometry(this);
        if (screenGeometry.isValid()) {
            QRect rect = geometry();
            rect.setX(screenGeometry.right() - rightMargin - rect.width() + 1);

            const int minTop = screenGeometry.top() + kSidebarVerticalMargin;
            const int maxTop = screenGeometry.bottom() - rect.height() + 1 - kSidebarVerticalMargin;
            const int targetTop = event->globalPosition().toPoint().y() - dockDragOffsetY;
            rect.moveTop(qBound(minTop, targetTop, maxTop));
            setGeometry(rect);
            dockStripTop = rect.top();
        }

        event->accept();
        return;
    }

    QMainWindow::mouseMoveEvent(event);
}

void MainWindow::mouseReleaseEvent(QMouseEvent *event)
{
    if (dockDragging && event && event->button() == Qt::LeftButton) {
        dockDragging = false;
        saveDockStripTop(dockStripTop);
        event->accept();
        return;
    }

    QMainWindow::mouseReleaseEvent(event);
}

void MainWindow::checkEdgeDocking() {
    if (sidebarPinned || trayRevealHoldActive || shouldSuppressSidebar() || !animation ||
        animation->state() == QAbstractAnimation::Running) {
        return;
    }

    if (!isDocked && !geometry().contains(QCursor::pos()) && leaveDockTimer &&
        !leaveDockTimer->isActive()) {
        leaveDockTimer->start(autoDockDelayMs());
    }
}

void MainWindow::onSettingsUpdated()
{
    {
        const QSettings settings = AppSettings::createSettings();
        dockDragEnabled = settings.value(AppSettings::kDockStripAllowDrag,
                                         AppSettings::kDefaultDockStripAllowDrag)
                              .toBool();
    }
    if (!dockDragEnabled) {
        dockDragging = false;
    }

    enforceHistoryLimit();
    if (isDocked) {
        dockSidebar(false);
    } else if (centralWidget) {
        centralWidget->setStyleSheet(ThemeManager::expandedPanelStyleSheet(currentPalette()));
    }
}

void MainWindow::clearClipboardHistory()
{
    if (historyList) {
        historyList->clear();
    }
    HistoryStore::clearStore();
}

int MainWindow::currentHistoryLimit() const
{
    QSettings settings = AppSettings::createSettings();
    const int limit =
        settings.value(AppSettings::kHistoryMaxItems, AppSettings::kDefaultHistoryMaxItems).toInt();
    return AppSettings::normalizeHistoryMaxItems(limit);
}

void MainWindow::enforceHistoryLimit()
{
    if (!historyList) {
        return;
    }

    const int limit = currentHistoryLimit();
    int excess = historyList->count() - limit;
    bool trimmed = false;
    while (excess > 0) {
        // 从底部向上找第一条未收藏的条目删除；收藏条目受上限保护。
        int row = historyList->count() - 1;
        while (row >= 0 && historyList->item(row)->data(HistoryItemDelegate::FavoriteRole).toBool()) {
            --row;
        }
        if (row < 0) {
            break;
        }
        delete historyList->takeItem(row);
        --excess;
        trimmed = true;
    }

    if (trimmed) {
        persistHistory();
    }
}

void MainWindow::onSettingsDialogVisibilityChanged(bool visible)
{
    settingsDialogVisible = visible;
    applySuppressionState();
}

void MainWindow::onRegionCaptureStateChanged(bool active)
{
    regionCaptureActive = active;
    if (active) {
        const QSettings settings = AppSettings::createSettings();
        regionCaptureShouldHideSidebar =
            settings.value(AppSettings::kHideSidebar, AppSettings::kDefaultHideSidebar).toBool();
    } else {
        regionCaptureShouldHideSidebar = false;
    }
    applySuppressionState();
}

void MainWindow::onPreviewDialogStateChanged(bool visible)
{
    previewDialogVisible = visible;
    applySuppressionState();
}

void MainWindow::onOpenSettings()
{
    if (tray) {
        tray->openSettingsDialog();
    }

    resetTopActionButtonVisual(githubButton);
    resetTopActionButtonVisual(themeToggleButton);
    resetTopActionButtonVisual(pinButton);
    resetTopActionButtonVisual(settingsButton);
    resetTopActionButtonVisual(exitButton);
}

void MainWindow::onOpenGitHub()
{
    QDesktopServices::openUrl(QUrl(AppSettings::kGitHubUrl));
}

void MainWindow::onTogglePinned(bool checked)
{
    sidebarPinned = checked;

    QSettings settings = AppSettings::createSettings();
    settings.setValue(AppSettings::kSidebarPinned, sidebarPinned);

    updatePinnedUi();

    if (sidebarPinned) {
        trayRevealHoldActive = false;
        if (trayRevealHoldTimer) {
            trayRevealHoldTimer->stop();
        }
        if (leaveDockTimer) {
            leaveDockTimer->stop();
        }
        if (hoverRevealTimer) {
            hoverRevealTimer->stop();
        }

        if (!shouldSuppressSidebar() && isDocked) {
            expandSidebar(true);
        }
        return;
    }

    if (!shouldSuppressSidebar() && !isDocked && !geometry().contains(QCursor::pos()) &&
        leaveDockTimer) {
        leaveDockTimer->start(autoDockDelayMs());
    }
}

void MainWindow::onRequestExit()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("\u9000\u51fa\u786e\u8ba4"));
    dialog.setModal(true);
    dialog.setMinimumWidth(320);

    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16, 14, 16, 12);
    layout->setSpacing(10);

    auto *label = new QLabel(QStringLiteral("\u786e\u8ba4\u9000\u51fa\u4fa7\u5f71\u5417\uff1f"), &dialog);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    layout->addWidget(label);

    auto *buttonBox = new QDialogButtonBox(&dialog);
    auto *confirmButton = buttonBox->addButton(QStringLiteral("\u786e\u8ba4"), QDialogButtonBox::AcceptRole);
    auto *cancelButton = buttonBox->addButton(QStringLiteral("\u53d6\u6d88"), QDialogButtonBox::RejectRole);
    Q_UNUSED(confirmButton);
    Q_UNUSED(cancelButton);
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() == QDialog::Accepted) {
        QApplication::quit();
    }
}

void MainWindow::updatePinnedUi()
{
    if (!pinButton) {
        return;
    }

    const QSignalBlocker blocker(pinButton);
    pinButton->setChecked(sidebarPinned);
    pinButton->setToolTip(sidebarPinned ? QStringLiteral("\u5df2\u56fa\u5b9a\u4fa7\u8fb9\u680f")
                                        : QStringLiteral("\u56fa\u5b9a\u4fa7\u8fb9\u680f"));
}

void MainWindow::onTrayLeftClicked()
{
    activateFromSecondInstance();
}

void MainWindow::activateFromSecondInstance()
{
    show();
    raise();
    activateWindow();

    if (!shouldSuppressSidebar()) {
        revealSidebarWithHold();
    }
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape && !isDocked && !sidebarPinned) {
        dockSidebar(false);
        event->accept();
        return;
    }
    QMainWindow::keyPressEvent(event);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);

        if (watched == historyList) {
            switch (keyEvent->key()) {
            case Qt::Key_Escape:
                if (!isDocked && !sidebarPinned) {
                    dockSidebar(false);
                }
                return true;
            case Qt::Key_Return:
            case Qt::Key_Enter:
                if (QListWidgetItem *item = historyList->currentItem()) {
                    restoreHistoryItem(item);
                    return true;
                }
                break;
            case Qt::Key_Delete: {
                const int row = historyList->currentRow();
                if (row >= 0) {
                    removeHistoryRow(row);
                    return true;
                }
                break;
            }
            default:
                break;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::revealSidebarWithHold()
{
    const QRect screenGeometry = resolveAvailableGeometry(this);
    if (!screenGeometry.isValid()) {
        return;
    }

    setMinimumWidth(0);
    setMaximumWidth(QWIDGETSIZE_MAX);
    setMinimumHeight(0);
    setMaximumHeight(QWIDGETSIZE_MAX);
    setFixedWidth(normalWidth);
    const int expandedHeight = qMax(320, screenGeometry.height() - 100);
    setFixedHeight(expandedHeight);

    QRect rect = geometry();
    const int maxWidth = qMax(220, screenGeometry.width() - (rightMargin * 2));
    rect.setWidth(qMin(width(), maxWidth));
    rect.setHeight(expandedHeight);
    rect.setX(screenGeometry.right() - rightMargin - rect.width() + 1);
    rect.moveTop(sidebarExpandedTop(screenGeometry, rect.height()));

    if (animation) {
        animation->stop();
    }
    if (hoverRevealTimer) {
        hoverRevealTimer->stop();
    }
    if (leaveDockTimer) {
        leaveDockTimer->stop();
    }

    clearMask();
    if (centralWidget) {
        centralWidget->setStyleSheet(ThemeManager::expandedPanelStyleSheet(currentPalette()));
    }
    setGeometry(rect);
    isDocked = false;
    setDockContentVisible(true);
    if (centralWidget && centralWidget->graphicsEffect()) {
        centralWidget->graphicsEffect()->setEnabled(true);
    }
    relayoutHistoryItems();
    updateDockMask();

    trayRevealHoldActive = !sidebarPinned;
    if (trayRevealHoldTimer && trayRevealHoldActive) {
        trayRevealHoldTimer->start(AppSettings::kTrayRevealHoldMs);
    } else if (trayRevealHoldTimer) {
        trayRevealHoldTimer->stop();
    }
}

void MainWindow::setDockContentVisible(bool visible)
{
    if (!centralWidget) {
        return;
    }

    const QList<QWidget *> children =
        centralWidget->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget *child : children) {
        if (child) {
            child->setVisible(visible);
        }
    }
}

bool MainWindow::shouldSuppressSidebar() const
{
    return settingsDialogVisible || previewDialogVisible ||
           (regionCaptureActive && regionCaptureShouldHideSidebar);
}

QRect MainWindow::dockTriggerRect() const
{
    const int triggerHeight = qMin(dockTriggerHeight, height());
    const int triggerTop = (height() - triggerHeight) / 2;
    return QRect(0, triggerTop, dockTriggerWidth, triggerHeight);
}

void MainWindow::updateDockMask()
{
    if (!isDocked) {
        clearMask();
        return;
    }

    // QRegion mask is binary and causes visible jagged edges on narrow rounded strips.
    // Keep the top-level window unmasked and rely on stylesheet rounded corners instead.
    clearMask();
}

void MainWindow::dockSidebar(bool animated)
{
    Q_UNUSED(animated);

    const QRect screenGeometry = resolveAvailableGeometry(this);
    if (!screenGeometry.isValid()) {
        return;
    }

    const QSettings settings = AppSettings::createSettings();
    const int stripWidth = settings.value(AppSettings::kDockStripWidth, AppSettings::kDefaultDockStripWidth).toInt();
    const int stripHeight = settings.value(AppSettings::kDockStripHeight, AppSettings::kDefaultDockStripHeight).toInt();
    const int stripBorderRadius = settings.value(AppSettings::kDockStripBorderRadius, AppSettings::kDefaultDockStripBorderRadius).toInt();

    dockTriggerWidth = qBound(AppSettings::kMinDockStripWidth, stripWidth, AppSettings::kMaxDockStripWidth);
    dockTriggerHeight = qBound(AppSettings::kMinDockStripHeight, stripHeight, AppSettings::kMaxDockStripHeight);
    const int safeStripRadius = qBound(0, stripBorderRadius, qMin(dockTriggerWidth, dockTriggerHeight) / 2);

    const AppSettings::ThemePalette palette = currentPalette();
    const QString stripColor = palette.buttonBackground;

    // Apply dock strip style (color and border radius)
    if (centralWidget) {
        centralWidget->setStyleSheet(
            ThemeManager::dockStripStyleSheet(palette, stripColor, safeStripRadius));
    }

    setMinimumWidth(0);
    setMaximumWidth(QWIDGETSIZE_MAX);
    setMinimumHeight(0);
    setMaximumHeight(QWIDGETSIZE_MAX);
    setFixedWidth(dockTriggerWidth);
    setFixedHeight(dockTriggerHeight);

    QRect targetRect = geometry();
    targetRect.setWidth(width());
    targetRect.setHeight(height());
    targetRect.setX(screenGeometry.right() - rightMargin - targetRect.width() + 1);
    int preferredTop = dockStripTop;
    if (preferredTop < 0) {
        const int centerY = geometry().center().y();
        preferredTop = centerY - (targetRect.height() / 2);
    }
    targetRect.moveTop(preferredTop);

    const int minTop = screenGeometry.top() + 10;
    const int maxTop = screenGeometry.bottom() - targetRect.height() + 1 - 10;
    targetRect.moveTop(qBound(minTop, targetRect.y(), maxTop));

    if (animation) {
        animation->stop();
    }
    setGeometry(targetRect);
    dockStripTop = targetRect.top();
    saveDockStripTop(dockStripTop);
    isDocked = true;
    setDockContentVisible(false);
    if (centralWidget && centralWidget->graphicsEffect()) {
        centralWidget->graphicsEffect()->setEnabled(false);
    }
    updateDockMask();
}

void MainWindow::expandSidebar(bool force)
{
    const bool visuallyDocked = isDocked || (geometry().width() <= dockTriggerWidth + 2);
    if (!visuallyDocked || shouldSuppressSidebar()) {
        return;
    }

    if (!force && animation && animation->state() == QAbstractAnimation::Running) {
        return;
    }

    const QRect screenGeometry = resolveAvailableGeometry(this);
    if (!screenGeometry.isValid()) {
        return;
    }

    setMinimumWidth(0);
    setMaximumWidth(QWIDGETSIZE_MAX);
    setMinimumHeight(0);
    setMaximumHeight(QWIDGETSIZE_MAX);
    setFixedWidth(normalWidth);
    const int expandedHeight = qMax(320, screenGeometry.height() - 100);
    setFixedHeight(expandedHeight);

    QRect rect = geometry();
    rect.setWidth(width());
    rect.setHeight(expandedHeight);
    rect.setX(screenGeometry.right() - rightMargin - rect.width() + 1);
    rect.moveTop(sidebarExpandedTop(screenGeometry, rect.height()));

    clearMask();
    if (animation) {
        animation->stop();
    }
    if (centralWidget) {
        centralWidget->setStyleSheet(ThemeManager::expandedPanelStyleSheet(currentPalette()));
    }

    if (force) {
        setGeometry(rect);
        isDocked = false;
        setDockContentVisible(true);
        if (centralWidget && centralWidget->graphicsEffect()) {
            centralWidget->graphicsEffect()->setEnabled(true);
        }
        relayoutHistoryItems();
        return;
    }

    if (!animation) {
        setGeometry(rect);
        isDocked = false;
        setDockContentVisible(true);
        if (centralWidget && centralWidget->graphicsEffect()) {
            centralWidget->graphicsEffect()->setEnabled(true);
        }
        relayoutHistoryItems();
        return;
    }

    animation->setEasingCurve(QEasingCurve::InOutCubic);
    animation->setStartValue(geometry());
    animation->setEndValue(rect);
    isDocked = false;
    setDockContentVisible(false);
    if (centralWidget && centralWidget->graphicsEffect()) {
        centralWidget->graphicsEffect()->setEnabled(true);
    }
    animation->start();
}

void MainWindow::applySuppressionState()
{
    if (shouldSuppressSidebar()) {
        if (hoverRevealTimer) {
            hoverRevealTimer->stop();
        }
        if (leaveDockTimer) {
            leaveDockTimer->stop();
        }
        trayRevealHoldActive = false;
        if (trayRevealHoldTimer) {
            trayRevealHoldTimer->stop();
        }
        dockSidebar(false);
        return;
    }

    if (sidebarPinned) {
        trayRevealHoldActive = false;
        if (trayRevealHoldTimer) {
            trayRevealHoldTimer->stop();
        }
        if (isDocked) {
            expandSidebar(true);
        }
        return;
    }

    updateDockMask();
}

void MainWindow::onToggleTheme()
{
    themeMode = isLightTheme() ? QStringLiteral("dark") : QStringLiteral("light");

    QSettings settings = AppSettings::createSettings();
    settings.setValue(AppSettings::kThemeMode, themeMode);
    settings.sync();

    applyTheme();
}

void MainWindow::applyTheme()
{
    themeMode = normalizeThemeModeValue(themeMode);
    updateTopBarIcons();
    updateThemeToggleUi();

    const AppSettings::ThemePalette palette = currentPalette();
    if (historyDelegate) {
        historyDelegate->setPalette(palette);
    }
    // 托盘右键菜单不是面板后代，挂到应用级样式上。
    qApp->setStyleSheet(ThemeManager::menuStyleSheet(palette));

    if (!centralWidget) {
        return;
    }

    if (isDocked) {
        const QSettings settings = AppSettings::createSettings();
        const int stripBorderRadius = settings.value(AppSettings::kDockStripBorderRadius,
                                                     AppSettings::kDefaultDockStripBorderRadius)
                                        .toInt();
        const int safeStripRadius = qBound(0, stripBorderRadius, qMin(width(), height()) / 2);
        const QString stripColor = palette.buttonBackground;
        centralWidget->setStyleSheet(
            ThemeManager::dockStripStyleSheet(palette, stripColor, safeStripRadius));
        updateDockMask();
    } else {
        centralWidget->setStyleSheet(ThemeManager::expandedPanelStyleSheet(palette));
    }

    relayoutHistoryItems();
}

void MainWindow::updateTopBarIcons()
{
    const QColor iconColor = isLightTheme() ? QColor(QStringLiteral("#202020"))
                                             : QColor(QStringLiteral("#F2F2F2"));

    if (githubButton) {
        githubButton->setIcon(loadThemeAwareSvgIcon(QStringLiteral(":/icons/github.svg"), iconColor));
    }

    if (pinButton) {
        pinButton->setIcon(loadThemeAwareSvgIcon(QStringLiteral(":/icons/pin.svg"), iconColor));
    }

    if (settingsButton) {
        settingsButton->setIcon(loadThemeAwareSvgIcon(QStringLiteral(":/icons/settings.svg"), iconColor));
    }

    if (exitButton) {
        exitButton->setIcon(loadThemeAwareSvgIcon(QStringLiteral(":/icons/shutdown.svg"), iconColor));
    }
}

bool MainWindow::isLightTheme() const
{
    return currentThemeMode() == QStringLiteral("light");
}

AppSettings::ThemePalette MainWindow::currentPalette() const
{
    return ThemeManager::paletteForMode(themeMode);
}

void MainWindow::relayoutHistoryItems()
{
    if (!historyList || !historyList->viewport()) {
        return;
    }

    // 条目高度由 delegate 依据当前视口宽度动态计算，宽度变化后只需重新布局。
    historyList->doItemsLayout();
    historyList->viewport()->update();
}

void MainWindow::saveDockStripTop(int top)
{
    if (top < 0) {
        return;
    }

    QSettings settings = AppSettings::createSettings();
    settings.setValue(AppSettings::kDockStripTop, top);
    settings.sync();
}

int MainWindow::autoDockDelayMs() const
{
    const QSettings settings = AppSettings::createSettings();
    return AppSettings::normalizeAutoDockDelay(
        settings.value(AppSettings::kAutoDockDelayMs, AppSettings::kDefaultAutoDockDelayMs)
            .toInt());
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    relayoutHistoryItems();
}

void MainWindow::updateThemeToggleUi()
{
    if (!themeToggleButton) {
        return;
    }

    if (isLightTheme()) {
        const QIcon icon = loadThemeAwareSvgIcon(QStringLiteral(":/icons/theme_light.svg"),
                                                 QColor(QStringLiteral("#202020")));
        themeToggleButton->setIcon(icon);
        themeToggleButton->setText(icon.isNull() ? QStringLiteral("\u25CB") : QString());
        themeToggleButton->setToolTip(
            QStringLiteral("\u5f53\u524d\uff1a\u6d45\u8272\u6a21\u5f0f\uff08\u70b9\u51fb\u5207\u6362\u6df1\u8272\uff09"));
    } else {
        const QIcon icon = loadThemeAwareSvgIcon(QStringLiteral(":/icons/theme_dark.svg"),
                                                 QColor(QStringLiteral("#F2F2F2")));
        themeToggleButton->setIcon(icon);
        themeToggleButton->setText(icon.isNull() ? QStringLiteral("\u263E") : QString());
        themeToggleButton->setToolTip(
            QStringLiteral("\u5f53\u524d\uff1a\u6df1\u8272\u6a21\u5f0f\uff08\u70b9\u51fb\u5207\u6362\u6d45\u8272\uff09"));
    }
}

QString MainWindow::currentThemeMode() const
{
    return normalizeThemeModeValue(themeMode);
}