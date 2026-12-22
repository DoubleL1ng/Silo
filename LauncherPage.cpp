#include "LauncherPage.h"
#include "SidebarEmptyState.h"
#include "LauncherDialogs.h"
#include "LauncherGrid.h"
#include "LauncherModel.h"
#include "LauncherShell.h"
#include "ThemeManager.h"
#include "UiIcons.h"
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QShowEvent>
#include <QSortFilterProxyModel>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>

namespace {
using namespace LauncherUi;
LauncherEntry fileEntry(const QString &path) {
    return {{}, QFileInfo(path).completeBaseName(), QDir::cleanPath(QDir::fromNativeSeparators(path))};
}
QString iconKey(const QString &path, qreal dpr) {
    return pathKey(path) + QLatin1Char('@') + QString::number(dpr, 'f', 2);
}
QIcon addIcon(const QColor &color, qreal dpr) {
    QPixmap pixmap(qRound(16 * dpr), qRound(16 * dpr));
    pixmap.fill(Qt::transparent); pixmap.setDevicePixelRatio(dpr);
    QPainter painter(&pixmap); painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, 1.7, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(8, 3), QPointF(8, 13));
    painter.drawLine(QPointF(3, 8), QPointF(13, 8));
    return QIcon(pixmap);
}
}

struct LauncherPage::Impl {
    LauncherModel *model = nullptr;
    LauncherShell *shell = nullptr;
    QSortFilterProxyModel *proxy = nullptr;
    LauncherGrid *grid = nullptr;
    QLineEdit *search = nullptr;
    QAction *searchLeading = nullptr, *searchClear = nullptr;
    QToolButton *add = nullptr;
    QStackedWidget *body = nullptr;
    SidebarEmptyState *emptyState = nullptr;
    QLabel *error = nullptr;
    QPushButton *retry = nullptr, *undo = nullptr;
    QWidget *errorRow = nullptr;
    QTimer *iconTimer = nullptr, *failureHold = nullptr;
    QSet<QString> requested, pending;
    QHash<QString, qint64> lastLaunch;
    QHash<QString, LauncherEntry> launchRequests;
    QElapsedTimer clock;
    bool dragging = false, pageDragging = false;
    int interactionDepth = 0;
};

LauncherPage::LauncherPage(QWidget *parent) : QWidget(parent), d(std::make_unique<Impl>())
{
    setAcceptDrops(true);
    d->clock.start();
    d->model = new LauncherModel(this);
    d->shell = new LauncherShell(this);
    d->proxy = new QSortFilterProxyModel(this);
    d->proxy->setSourceModel(d->model);
    d->proxy->setFilterRole(LauncherModel::NameRole);
    d->proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);

    auto *layout = new QVBoxLayout(this); layout->setContentsMargins(0, 0, 0, 0); layout->setSpacing(12);
    auto *searchRow = new QHBoxLayout; searchRow->setSpacing(8);
    d->search = new QLineEdit(this); d->search->setPlaceholderText(QStringLiteral("搜索应用"));
    d->search->setAccessibleName(QStringLiteral("搜索应用")); d->search->setClearButtonEnabled(false); d->search->setFixedHeight(34);
    d->searchLeading = d->search->addAction(QIcon(), QLineEdit::LeadingPosition);
    d->searchClear = d->search->addAction(QIcon(), QLineEdit::TrailingPosition);
    d->searchClear->setVisible(false);
    d->searchClear->setToolTip(QStringLiteral("清除搜索"));
    connect(d->searchClear, &QAction::triggered, this, [this] { d->search->clear(); d->search->setFocus(); });
    d->search->installEventFilter(this); searchRow->addWidget(d->search, 1);
    d->add = new QToolButton(this); d->add->setObjectName("topActionButton"); d->add->setFixedSize(32, 32); d->add->setIconSize(QSize(16, 16));
    d->add->setToolTip(QStringLiteral("添加应用")); d->add->setAccessibleName(QStringLiteral("添加应用")); searchRow->addWidget(d->add);
    layout->addLayout(searchRow);

    d->body = new QStackedWidget(this); d->body->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    d->grid = new LauncherGrid(d->body); d->grid->setModel(d->proxy); d->grid->installEventFilter(this);
    d->body->addWidget(d->grid);
    d->emptyState = new SidebarEmptyState(d->body);
    d->body->addWidget(d->emptyState); layout->addWidget(d->body, 1);

    d->errorRow = new QWidget(this); auto *errorLayout = new QVBoxLayout(d->errorRow); errorLayout->setContentsMargins(0, 0, 0, 0); errorLayout->setSpacing(8);
    d->error = new QLabel(d->errorRow); d->error->setTextFormat(Qt::PlainText); d->error->setObjectName("errorLabel"); d->error->setWordWrap(true); errorLayout->addWidget(d->error);
    d->retry = new QPushButton(QStringLiteral("重试"), d->errorRow); errorLayout->addWidget(d->retry, 0, Qt::AlignLeft); layout->addWidget(d->errorRow); d->errorRow->hide();
    d->undo = new QPushButton(QStringLiteral("撤销移除"), this); d->undo->setObjectName("viewerToolButton"); layout->addWidget(d->undo, 0, Qt::AlignHCenter); d->undo->hide();
    d->iconTimer = new QTimer(this); d->iconTimer->setSingleShot(true);
    d->failureHold = new QTimer(this); d->failureHold->setSingleShot(true); d->failureHold->setInterval(3000);
    connect(d->failureHold, &QTimer::timeout, this, &LauncherPage::holdChanged);
    connect(d->iconTimer, &QTimer::timeout, this, &LauncherPage::requestVisibleIcons);
    connect(d->add, &QToolButton::clicked, this, &LauncherPage::openAddDialog);
    connect(d->emptyState->action, &QPushButton::clicked, this, [this] { if (!d->search->text().trimmed().isEmpty()) { d->search->clear(); focusSearch(); } else openAddDialog(); });
    connect(d->retry, &QPushButton::clicked, d->model, &LauncherModel::retry);
    connect(d->undo, &QPushButton::clicked, d->model, &LauncherModel::undoRemove);
    connect(d->model, &LauncherModel::feedback, this, &LauncherPage::feedback);
    connect(d->model, &LauncherModel::stateChanged, this, &LauncherPage::refreshState);
    connect(d->model, &LauncherModel::undoChanged, d->undo, &QWidget::setVisible);
    connect(d->model, &LauncherModel::changed, this, [this] { refreshState(); d->iconTimer->start(); });
    connect(d->model, &QAbstractItemModel::modelReset, this, [this] { d->requested.clear(); d->iconTimer->start(); });
    connect(d->search, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (d->searchClear) d->searchClear->setVisible(!text.isEmpty());
        d->proxy->setFilterFixedString(text.trimmed());
        if (!d->grid->currentIndex().isValid() && d->proxy->rowCount()) d->grid->setCurrentIndex(d->proxy->index(0, 0));
        refreshState(); d->iconTimer->start();
    });
    connect(d->search, &QLineEdit::returnPressed, this, [this] {
        const auto index = d->grid->currentIndex().isValid() ? d->grid->currentIndex() : d->proxy->index(0, 0);
        if (index.isValid()) launchEntry(index.data(LauncherModel::IdRole).toString());
    });
    connect(d->grid, &QListView::customContextMenuRequested, this, &LauncherPage::openMenu);
    connect(d->grid->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { d->iconTimer->start(); });
    d->grid->openEntry = [this](const QString &id) { launchEntry(id); };
    d->grid->removeEntry = [this](const QString &id) { d->model->removeEntry(id); };
    d->grid->moveEntry = [this](const QString &id, const QString &before) { d->model->moveEntry(id, before); };
    d->grid->addFiles = [this](const QStringList &paths) { addPaths(paths); };
    d->grid->allowAdd = [this] { return d->model->writable(); };
    d->grid->allowReorder = [this] { return d->model->writable() && d->search->text().trimmed().isEmpty(); };
    d->grid->reorderUnavailable = [this] { emit feedback(QStringLiteral("清空搜索后可调整顺序")); };
    d->grid->dragState = [this](bool active) { d->dragging = active; emit holdChanged(); };
    d->grid->viewportChanged = [this] { d->iconTimer->start(); };
    connect(d->shell, &LauncherShell::iconReady, this, [this](const QString &path, const QImage &image) {
        if (image.isNull()) {
            const QString prefix = pathKey(path) + QLatin1Char('@');
            for (auto it = d->requested.begin(); it != d->requested.end();)
                if (it->startsWith(prefix)) it = d->requested.erase(it); else ++it;
            return;
        }
        d->model->setIcon(path, image);
    });
    connect(d->shell, &LauncherShell::launchFinished, this,
        [this](const QString &requestId, bool accepted, const QString &error, bool cancelled) {
        const auto found = d->launchRequests.find(requestId);
        if (found == d->launchRequests.end()) return;
        const LauncherEntry launched = found.value();
        d->launchRequests.erase(found);
        d->pending.remove(launched.id);
        const auto current = d->model->entry(launched.id);
        const bool unchanged = !current.id.isEmpty() && pathKey(current.path) == pathKey(launched.path);
        if (unchanged && accepted) d->grid->setFailure(launched.id, {});
        else if (unchanged && !cancelled) {
            const QString message = error.isEmpty() ? QStringLiteral("无法打开应用，请重新选择位置或稍后重试。") : error;
            d->grid->setFailure(launched.id, message);
            d->failureHold->start();
            emit feedback(message);
        }
        // Release pending state before MainWindow decides whether this request may close the panel.
        emit launchCompleted(requestId, accepted && unchanged);
        emit holdChanged();
    });
    refreshTheme(); refreshState(); d->model->load();
}
LauncherPage::~LauncherPage() = default;

void LauncherPage::refreshState()
{
    const bool empty = d->proxy->rowCount() == 0;
    const bool searching = !d->search->text().trimmed().isEmpty();
    d->body->setCurrentIndex(empty ? 1 : 0);
    d->add->setEnabled(d->model->writable());
    if (!d->model->writable()) {
        d->emptyState->setContent("apps", d->model->error().isEmpty() ? QStringLiteral("正在读取应用…") : QStringLiteral("暂时无法读取应用"));
    } else if (searching) {
        d->emptyState->setContent("search", QStringLiteral("没有找到应用"), QStringLiteral("换个名称试试"), QStringLiteral("清空搜索"));
    } else {
        d->emptyState->setContent("apps", QStringLiteral("添加常用应用"), QStringLiteral("也可以将程序或快捷方式拖到这里"), QStringLiteral("添加应用"));
    }
    d->error->setText(d->model->error()); d->errorRow->setVisible(!d->model->error().isEmpty());
    d->retry->setText(d->model->writable() ? QStringLiteral("重试保存") : QStringLiteral("重新读取"));
}
void LauncherPage::requestVisibleIcons()
{
    if (!isVisible() || !d->grid->isVisible()) return;
    const auto rows = d->grid->visibleRows();
    const qreal dpr = devicePixelRatioF();
    for (int row = rows.first; row < rows.second; ++row) {
        const QString path = d->proxy->index(row, 0).data(LauncherModel::PathRole).toString();
        const QString key = iconKey(path, dpr);
        if (d->requested.contains(key)) continue;
        d->requested.insert(key);
        d->shell->requestIcon(path, 32, dpr);
    }
}
void LauncherPage::selectEntry(const QString &id)
{
    if (id.isEmpty()) return;
    d->search->clear();
    for (int row = 0; row < d->proxy->rowCount(); ++row) {
        const auto index = d->proxy->index(row, 0);
        if (index.data(LauncherModel::IdRole).toString() != id) continue;
        d->grid->setCurrentIndex(index);
        d->grid->scrollTo(index);
        d->grid->setFocus();
        break;
    }
}
void LauncherPage::addEntries(const QList<LauncherEntry> &entries)
{
    if (entries.isEmpty() || !d->model->writable()) return;
    QString existingId;
    for (const auto &candidate : entries) {
        for (const auto &entry : d->model->entries()) {
            if (pathKey(candidate.path) == pathKey(entry.path)) { existingId = entry.id; break; }
        }
        if (!existingId.isEmpty()) break;
    }
    const auto added = d->model->addEntries(entries);
    selectEntry(added.isEmpty() ? existingId : added.first());
    d->iconTimer->start();
}
void LauncherPage::addPaths(const QStringList &paths)
{
    QList<LauncherEntry> entries;
    for (const auto &path : paths) if (supportedPath(path)) entries.append(fileEntry(path));
    addEntries(entries);
}
void LauncherPage::openAddDialog()
{
    if (!d->model->writable() || d->interactionDepth) return;
    ++d->interactionDepth; emit holdChanged();
    addEntries(chooseLauncherEntries(d->model, d->shell, this));
    --d->interactionDepth; focusPage(); emit holdChanged(); d->iconTimer->start();
}
void LauncherPage::launchEntry(const QString &id)
{
    const auto entry = d->model->entry(id);
    if (entry.id.isEmpty() || d->pending.contains(id)) return;
    const qint64 now = d->clock.elapsed();
    if (d->lastLaunch.contains(id) && now - d->lastLaunch.value(id) < QApplication::doubleClickInterval()) return;
    const QString requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    d->lastLaunch.insert(id, now);
    d->pending.insert(id);
    d->launchRequests.insert(requestId, entry);
    d->failureHold->stop();
    emit holdChanged();
    emit launchRequested(requestId);
    d->shell->launch(requestId, entry.path);
}
void LauncherPage::openMenu(const QPoint &position)
{
    auto index = d->grid->indexAt(position);
    if (!index.isValid() && position.x() < 0) index = d->grid->currentIndex();
    const QString id = index.data(LauncherModel::IdRole).toString();
    if (id.isEmpty()) return;
    d->grid->setCurrentIndex(index);
    ++d->interactionDepth; emit holdChanged();
    QMenu menu(this);
    auto *open = menu.addAction(QStringLiteral("打开"));
    QAction *repair = nullptr;
    if (!d->grid->failure(id).isEmpty()) {
        repair = menu.addAction(QStringLiteral("重新选择位置…"));
        repair->setEnabled(d->model->writable());
    }
    auto *edit = menu.addAction(QStringLiteral("编辑…")); edit->setEnabled(d->model->writable());
    auto *refresh = menu.addAction(QStringLiteral("刷新图标"));
    menu.addSeparator();
    auto *remove = menu.addAction(QStringLiteral("移除")); remove->setEnabled(d->model->writable());
    const auto chosen = menu.exec(d->grid->viewport()->mapToGlobal(
        position.x() < 0 ? d->grid->visualRect(index).center() : position));
    --d->interactionDepth;
    if (chosen == open) launchEntry(id);
    else if (repair && chosen == repair) editEntry(id, true);
    else if (chosen == edit) editEntry(id);
    else if (chosen == refresh) refreshIcon(id);
    else if (chosen == remove) d->model->removeEntry(id);
    emit holdChanged();
}
void LauncherPage::refreshIcon(const QString &id)
{
    const auto entry = d->model->entry(id);
    if (entry.id.isEmpty()) return;
    const QString prefix = pathKey(entry.path) + QLatin1Char('@');
    for (auto it = d->requested.begin(); it != d->requested.end();)
        if (it->startsWith(prefix)) it = d->requested.erase(it); else ++it;
    const qreal dpr = devicePixelRatioF();
    d->requested.insert(iconKey(entry.path, dpr));
    d->shell->requestIcon(entry.path, 32, dpr, true);
}
void LauncherPage::editEntry(const QString &id, bool chooseLocationOnly)
{
    if (!d->model->writable() || d->model->entry(id).id.isEmpty()) return;
    ++d->interactionDepth; emit holdChanged();
    if (editLauncherEntry(d->model, id, this, chooseLocationOnly)) {
        d->grid->setFailure(id, {});
        d->lastLaunch.remove(id);
        refreshIcon(id);
        selectEntry(id);
    }
    --d->interactionDepth; focusPage(); emit holdChanged(); d->iconTimer->start();
}
void LauncherPage::focusSearch() { d->search->setFocus(); d->search->selectAll(); }
bool LauncherPage::escapeSearch()
{
    if (d->search->text().isEmpty()) return false;
    d->search->clear(); focusPage(); return true;
}
void LauncherPage::focusPage()
{
    if (d->proxy->rowCount()) {
        if (!d->grid->currentIndex().isValid()) d->grid->setCurrentIndex(d->proxy->index(0, 0));
        d->grid->setFocus();
    } else if (d->emptyState->action->isVisible()) d->emptyState->action->setFocus();
    else d->search->setFocus();
}
bool LauncherPage::holdsOpen() const
{
    return d->dragging || d->pageDragging || d->interactionDepth > 0 || !d->pending.isEmpty() || d->failureHold->isActive()
        || (window()->isActiveWindow() && d->search->hasFocus());
}
bool LauncherPage::hasPendingChanges() const { return d->model->hasPendingChanges(); }
QString LauncherPage::storageError() const { return d->model->error(); }
bool LauncherPage::flush(int timeoutMs) { return d->model->flush(timeoutMs); }
void LauncherPage::refreshTheme()
{
    const auto colors = ThemeManager::paletteFromSettings();
    const auto dpr = devicePixelRatioF();
    if (d->searchLeading) d->searchLeading->setIcon(tintedIcon("search", colors.secondaryText, dpr, 13));
    if (d->searchClear) d->searchClear->setIcon(tintedIcon("close", colors.secondaryText, dpr, 12));
    d->add->setIcon(addIcon(QColor(colors.text), dpr));
    d->emptyState->setTint(colors.secondaryText);
    d->grid->setTheme(colors);
    d->iconTimer->start();
}
bool LauncherPage::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == d->search || watched == d->grid) && (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut))
        QTimer::singleShot(0, this, [this] { emit holdChanged(); });
    if (event->type() == QEvent::DevicePixelRatioChange) { refreshTheme(); d->iconTimer->start(); }
    return QWidget::eventFilter(watched, event);
}
void LauncherPage::showEvent(QShowEvent *event) { QWidget::showEvent(event); refreshTheme(); d->iconTimer->start(); }
void LauncherPage::dragEnterEvent(QDragEnterEvent *event)
{
    if (d->model->writable() && !mimePaths(event->mimeData()).isEmpty()) {
        d->pageDragging = true; emit holdChanged();
        event->setDropAction(Qt::CopyAction); event->accept();
    } else event->ignore();
}
void LauncherPage::dragLeaveEvent(QDragLeaveEvent *event)
{
    d->pageDragging = false; emit holdChanged(); event->accept();
}
void LauncherPage::dropEvent(QDropEvent *event)
{
    const auto paths = mimePaths(event->mimeData());
    if (d->model->writable() && !paths.isEmpty()) {
        addPaths(paths); event->setDropAction(Qt::CopyAction); event->accept();
    } else event->ignore();
    d->pageDragging = false; emit holdChanged();
}
void LauncherPage::hideEvent(QHideEvent *event)
{
    d->pageDragging = false; emit holdChanged();
    QWidget::hideEvent(event);
}
