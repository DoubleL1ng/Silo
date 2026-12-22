#include "LauncherGrid.h"
#include "LauncherModel.h"
#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDir>
#include <QFileInfo>
#include <QHelpEvent>
#include <QHideEvent>
#include <QIcon>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QToolTip>

namespace {
const QString appMime = QStringLiteral("application/x-silo-launcher-entry");
constexpr int cellHeight = 100;
}
namespace LauncherUi {
QString pathKey(const QString &path) { return QDir::cleanPath(QDir::fromNativeSeparators(path)).toCaseFolded(); }
bool supportedPath(const QString &path) {
    const auto suffix = QFileInfo(path).suffix();
    return !path.contains(QChar::Null) && QDir::isAbsolutePath(path)
        && (suffix.compare("exe", Qt::CaseInsensitive) == 0 || suffix.compare("lnk", Qt::CaseInsensitive) == 0);
}
QStringList mimePaths(const QMimeData *mime) {
    QStringList paths;
    if (mime && mime->hasUrls()) for (const auto &url : mime->urls())
        if (url.isLocalFile() && supportedPath(url.toLocalFile())) paths.append(url.toLocalFile());
    return paths;
}
void paintAppIcon(QPainter *p, const QRect &rect, const QIcon &icon, const QColor &color) {
    if (!icon.isNull()) { icon.paint(p, rect); return; }
    p->save(); p->setRenderHint(QPainter::Antialiasing);
    QColor fill = color; fill.setAlpha(14); p->setBrush(fill); p->setPen(QPen(color, 1.4));
    const auto body = QRectF(rect).adjusted(3, 4, -3, -4);
    p->drawRoundedRect(body, 5, 5);
    p->drawLine(QPointF(body.left() + 1, body.top() + 7), QPointF(body.right() - 1, body.top() + 7)); p->restore();
}
}
class AppDelegate final : public QStyledItemDelegate {
public:
    explicit AppDelegate(LauncherGrid *view) : QStyledItemDelegate(view), view(view) {}
    AppSettings::ThemePalette colors;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return QSize(view->gridSize().width(), cellHeight); }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const QRect tile = option.rect.adjusted(4, 4, -4, -4);
        const QString id = index.data(LauncherModel::IdRole).toString();
        const bool pressed = view->pressedEntry() == id;
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hover = option.state.testFlag(QStyle::State_MouseOver);
        p->save(); p->setRenderHint(QPainter::Antialiasing); p->setPen(Qt::NoPen);
        if (pressed || selected || hover) {
            p->setBrush(QColor(pressed ? colors.buttonPressed : selected ? colors.selected : colors.cardHover)); p->drawRoundedRect(tile, 8, 8);
        }
        if (option.state.testFlag(QStyle::State_HasFocus)) {
            p->setBrush(Qt::NoBrush); p->setPen(QPen(QColor(colors.accent), 1)); p->drawRoundedRect(tile.adjusted(1, 1, -1, -1), 7, 7);
        }
        const QRect iconRect(tile.center().x() - 16, tile.top() + 8, 32, 32);
        LauncherUi::paintAppIcon(p, iconRect, qvariant_cast<QIcon>(index.data(Qt::DecorationRole)), QColor(colors.secondaryText));
        if (!view->failure(id).isEmpty()) {
            const QRect badge(iconRect.right() - 7, iconRect.bottom() - 7, 13, 13);
            p->setPen(QPen(QColor(colors.background), 2)); p->setBrush(QColor(colors.error)); p->drawEllipse(badge);
            p->setPen(QPen(QColor(colors.accentText), 1.4, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(QPointF(badge.center().x(), badge.top() + 3), QPointF(badge.center().x(), badge.top() + 6));
            p->drawPoint(QPointF(badge.center().x(), badge.top() + 9));
        }
        QFont font = option.font; font.setPixelSize(14); font.setWeight(QFont::Normal); p->setFont(font); p->setPen(QColor(colors.text));
        const QString name = index.data(LauncherModel::NameRole).toString().simplified();
        const int width = qMax(20, tile.width() - 8);
        QTextLayout text(name, font); QTextOption opts; opts.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere); text.setTextOption(opts);
        text.beginLayout(); auto line = text.createLine(); int length = int(name.size());
        if (line.isValid()) { line.setLineWidth(width); length = line.textLength(); } text.endLayout();
        const int top = iconRect.bottom() + 7;
        p->drawText(QRect(tile.left() + 4, top, width, 19), Qt::AlignCenter, name.left(length).trimmed());
        const QString rest = name.mid(length).trimmed();
        if (!rest.isEmpty()) p->drawText(QRect(tile.left() + 4, top + 19, width, 19), Qt::AlignCenter, QFontMetrics(font).elidedText(rest, Qt::ElideRight, width));
        p->restore();
    }
private:
    LauncherGrid *view;
};
LauncherGrid::LauncherGrid(QWidget *parent) : QListView(parent), delegate(new AppDelegate(this)) {
    setViewMode(QListView::IconMode); setMovement(QListView::Static); setFlow(QListView::LeftToRight); setWrapping(true);
    setResizeMode(QListView::Adjust); setLayoutMode(QListView::SinglePass); setUniformItemSizes(true); setSpacing(0);
    setSelectionMode(QAbstractItemView::SingleSelection); setEditTriggers(QAbstractItemView::NoEditTriggers);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setMouseTracking(true); setAcceptDrops(true); viewport()->setAcceptDrops(true); setDropIndicatorShown(false);
    setItemDelegate(delegate); setContextMenuPolicy(Qt::CustomContextMenu); setAccessibleName(QStringLiteral("应用列表"));
    edgeTimer.setInterval(35);
    connect(&edgeTimer, &QTimer::timeout, this, [this] {
        if (!hoveringDrag) { edgeTimer.stop(); return; }
        int step = 0;
        if (dragPoint.y() < 36) step = -qBound(4, (36 - dragPoint.y()) / 2, 20);
        else if (dragPoint.y() > viewport()->height() - 36) step = qBound(4, (dragPoint.y() - viewport()->height() + 36) / 2, 20);
        if (!step) { edgeTimer.stop(); return; }
        verticalScrollBar()->setValue(verticalScrollBar()->value() + step);
        if (internalHover) updateDropPosition(dragPoint);
        if (viewportChanged) viewportChanged();
    });
}
void LauncherGrid::setTheme(const AppSettings::ThemePalette &palette) { colors = palette; delegate->colors = palette; viewport()->update(); }
void LauncherGrid::setFailure(const QString &id, const QString &message) { if (message.isEmpty()) failures.remove(id); else failures.insert(id, message); viewport()->update(); }
QString LauncherGrid::failure(const QString &id) const { return failures.value(id); }
QPair<int, int> LauncherGrid::visibleRows(int bufferRows) const {
    const int count = model() ? model()->rowCount() : 0;
    const int top = qMax(0, verticalScrollBar()->value() / cellHeight - bufferRows) * 3;
    const int bottom = ((verticalScrollBar()->value() + viewport()->height() + cellHeight - 1) / cellHeight + bufferRows) * 3;
    return {qMin(top, count), qMin(bottom, count)};
}
void LauncherGrid::updateGrid() { const QSize wanted(qMax(40, viewport()->width() / 3), cellHeight); if (gridSize() != wanted) setGridSize(wanted); }
void LauncherGrid::resizeEvent(QResizeEvent *event) { QListView::resizeEvent(event); updateGrid(); }
bool LauncherGrid::viewportEvent(QEvent *event) {
    if (event->type() == QEvent::Resize) QTimer::singleShot(0, this, [this] { updateGrid(); if (viewportChanged) viewportChanged(); });
    if (event->type() == QEvent::ToolTip) {
        const auto *help = static_cast<QHelpEvent *>(event); const auto index = indexAt(help->pos());
        const QString message = failure(index.data(LauncherModel::IdRole).toString());
        if (!message.isEmpty()) { QToolTip::showText(help->globalPos(), index.data(LauncherModel::NameRole).toString() + '\n' + message + QStringLiteral("\n右键可重新选择位置"), this); return true; }
    }
    return QListView::viewportEvent(event);
}
void LauncherGrid::mousePressEvent(QMouseEvent *event) {
    pressedId.clear(); if (event->button() == Qt::LeftButton) { pressedId = indexAt(event->position().toPoint()).data(LauncherModel::IdRole).toString(); pressPoint = event->position().toPoint(); }
    QListView::mousePressEvent(event); viewport()->update();
}
void LauncherGrid::mouseMoveEvent(QMouseEvent *event) {
    if (!pressedId.isEmpty() && event->buttons().testFlag(Qt::LeftButton) && (event->position().toPoint() - pressPoint).manhattanLength() >= QApplication::startDragDistance()) {
        const QString id = pressedId; pressedId.clear(); viewport()->update();
        if (allowReorder && !allowReorder()) { if (reorderUnavailable) reorderUnavailable(); return; }
        QDrag drag(this); auto *mime = new QMimeData; mime->setData(appMime, id.toUtf8()); drag.setMimeData(mime);
        const QIcon icon = qvariant_cast<QIcon>(currentIndex().data(Qt::DecorationRole));
        if (!icon.isNull()) { drag.setPixmap(icon.pixmap(QSize(32, 32), devicePixelRatioF())); drag.setHotSpot(QPoint(16, 16)); }
        internalDrag = true; updateDragState(); drag.exec(Qt::MoveAction); internalDrag = false; endHoverDrag(); updateDragState(); return;
    }
    QListView::mouseMoveEvent(event);
}
void LauncherGrid::mouseReleaseEvent(QMouseEvent *event) {
    const QString id = pressedId; pressedId.clear(); QListView::mouseReleaseEvent(event); viewport()->update();
    if (event->button() == Qt::LeftButton && !id.isEmpty() && indexAt(event->position().toPoint()).data(LauncherModel::IdRole).toString() == id && openEntry) openEntry(id);
}
void LauncherGrid::mouseDoubleClickEvent(QMouseEvent *event) { pressedId.clear(); viewport()->update(); event->accept(); }
void LauncherGrid::keyPressEvent(QKeyEvent *event) {
    const QString id = currentIndex().data(LauncherModel::IdRole).toString();
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !id.isEmpty()) { if (!event->isAutoRepeat() && openEntry) openEntry(id); event->accept(); return; }
    if (event->key() == Qt::Key_Delete && !id.isEmpty()) { if (!event->isAutoRepeat() && removeEntry) removeEntry(id); event->accept(); return; }
    QListView::keyPressEvent(event);
}
void LauncherGrid::updateDragState() { const bool active = internalDrag || hoveringDrag; if (active != reportedDrag) { reportedDrag = active; if (dragState) dragState(active); } }
void LauncherGrid::endHoverDrag() { hoveringDrag = internalHover = false; dropRow = -1; edgeTimer.stop(); viewport()->update(); updateDragState(); }
void LauncherGrid::updateDropPosition(const QPoint &position) {
    const auto index = indexAt(position);
    dropRow = index.isValid() ? index.row() + (position.x() > visualRect(index).center().x() ? 1 : 0) : model()->rowCount(); viewport()->update();
}
void LauncherGrid::dragEnterEvent(QDragEnterEvent *event) {
    const bool own = event->source() == this && event->mimeData()->hasFormat(appMime) && (!allowReorder || allowReorder());
    const bool external = event->source() != this && (!allowAdd || allowAdd()) && !LauncherUi::mimePaths(event->mimeData()).isEmpty();
    if (!own && !external) { event->ignore(); return; }
    hoveringDrag = true; internalHover = own; updateDragState(); event->setDropAction(own ? Qt::MoveAction : Qt::CopyAction); event->accept();
}
void LauncherGrid::dragMoveEvent(QDragMoveEvent *event) {
    const bool own = event->source() == this && event->mimeData()->hasFormat(appMime) && (!allowReorder || allowReorder());
    const bool external = event->source() != this && (!allowAdd || allowAdd()) && !LauncherUi::mimePaths(event->mimeData()).isEmpty();
    if (!own && !external) { endHoverDrag(); event->ignore(); return; }
    hoveringDrag = true; internalHover = own; dragPoint = event->position().toPoint(); updateDragState();
    if (own) updateDropPosition(dragPoint); else { dropRow = -1; viewport()->update(); }
    if (dragPoint.y() < 36 || dragPoint.y() > viewport()->height() - 36) edgeTimer.start(); else edgeTimer.stop();
    event->setDropAction(own ? Qt::MoveAction : Qt::CopyAction); event->accept();
}
void LauncherGrid::dragLeaveEvent(QDragLeaveEvent *event) { endHoverDrag(); event->accept(); }
void LauncherGrid::dropEvent(QDropEvent *event) {
    if (event->source() == this && event->mimeData()->hasFormat(appMime) && (!allowReorder || allowReorder())) {
        updateDropPosition(event->position().toPoint());
        const auto id = QString::fromUtf8(event->mimeData()->data(appMime));
        const auto before = dropRow >= 0 && dropRow < model()->rowCount() ? model()->index(dropRow, 0).data(LauncherModel::IdRole).toString() : QString();
        if (moveEntry) moveEntry(id, before); event->setDropAction(Qt::MoveAction); event->accept();
    } else {
        const auto paths = LauncherUi::mimePaths(event->mimeData());
        if ((!allowAdd || allowAdd()) && !paths.isEmpty() && addFiles) { addFiles(paths); event->setDropAction(Qt::CopyAction); event->accept(); } else event->ignore();
    }
    endHoverDrag();
}
void LauncherGrid::paintEvent(QPaintEvent *event) {
    QListView::paintEvent(event);
    if (dropRow < 0 || !model() || !model()->rowCount()) return;
    const int row = qMin(dropRow, model()->rowCount() - 1); const QRect rect = visualRect(model()->index(row, 0)).adjusted(4, 4, -4, -4);
    QPainter p(viewport()); p.setRenderHint(QPainter::Antialiasing);
    QColor fill(colors.accent); fill.setAlpha(15); p.setPen(Qt::NoPen); p.setBrush(fill); p.drawRoundedRect(rect, 8, 8);
    const int x = dropRow == model()->rowCount() ? rect.right() + 2 : rect.left() - 2;
    p.setPen(QPen(QColor(colors.accent), 2, Qt::SolidLine, Qt::RoundCap)); p.drawLine(QPoint(x, rect.top() + 8), QPoint(x, rect.bottom() - 8));
}
void LauncherGrid::hideEvent(QHideEvent *event) { pressedId.clear(); endHoverDrag(); QListView::hideEvent(event); }
