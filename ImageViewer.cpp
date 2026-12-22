#include "ImageViewer.h"
#include "ThemeManager.h"
#include <QEvent>
#include <QFrame>
#include <QGraphicsPixmapItem>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <cmath>

ImageCanvas::ImageCanvas(QWidget *parent) : QGraphicsView(parent)
{
    setScene(new QGraphicsScene(this));
    setDragMode(ScrollHandDrag);
    setTransformationAnchor(NoAnchor);
    setResizeAnchor(AnchorViewCenter);
    setFrameShape(QFrame::NoFrame);
    setRenderHint(QPainter::SmoothPixmapTransform);
    setFocusPolicy(Qt::StrongFocus);
}
void ImageCanvas::setImage(const QImage &source)
{
    scene()->clear();
    imageSize = source.size();
    if (!source.isNull()) {
        QPixmap pixmap = QPixmap::fromImage(source);
        pixmap.setDevicePixelRatio(1);
        scene()->addPixmap(pixmap);
    }
    scene()->setSceneRect(QRectF(QPointF(), QSizeF(imageSize)));
    fitImage();
}
void ImageCanvas::applyScale()
{
    resetTransform();
    scale(scaleValue / devicePixelRatioF(), scaleValue / devicePixelRatioF());
    emit zoomChanged(scaleValue);
}
void ImageCanvas::fitImage()
{
    if (adjusting) return;
    QScopedValueRollback<bool> guard(adjusting, true);
    fitting = true;
    if (!hasImage()) return;
    const auto size = viewport()->size() - QSize(8, 8);
    scaleValue = qMin(1.0, qMin(size.width() * devicePixelRatioF() / imageSize.width(), size.height() * devicePixelRatioF() / imageSize.height()));
    scaleValue = qMax(0.0001, scaleValue);
    applyScale();
    centerOn(sceneRect().center());
}
void ImageCanvas::setZoom(qreal value, QPoint anchor)
{
    if (!hasImage() || adjusting) return;
    QScopedValueRollback<bool> guard(adjusting, true);
    if (anchor.isNull()) anchor = viewport()->rect().center();
    const QPointF before = mapToScene(anchor);
    fitting = false;
    scaleValue = qBound(0.1, value, 8.0);
    applyScale();
    const QPointF after = mapToScene(anchor);
    const QPointF center = mapToScene(viewport()->rect().center());
    centerOn(center + before - after);
}
void ImageCanvas::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
    if (fitting) fitImage();
}
bool ImageCanvas::event(QEvent *event)
{
    const bool result = QGraphicsView::event(event);
    if (event->type() == QEvent::DevicePixelRatioChange) { if (fitting) fitImage(); else applyScale(); }
    return result;
}
void ImageCanvas::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        setZoom(scaleValue * std::pow(1.2, event->angleDelta().y() / 120.0), event->position().toPoint());
        event->accept(); return;
    }
    if (event->modifiers().testFlag(Qt::ShiftModifier)) {
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - event->angleDelta().y());
        event->accept(); return;
    }
    QGraphicsView::wheelEvent(event);
}
void ImageCanvas::keyPressEvent(QKeyEvent *event)
{
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        if (event->key() == Qt::Key_0) { fitImage(); return; }
        if (event->key() == Qt::Key_1) { setZoom(1); return; }
        if (event->key() == Qt::Key_Plus || event->key() == Qt::Key_Equal) { setZoom(scaleValue * 1.25); return; }
        if (event->key() == Qt::Key_Minus) { setZoom(scaleValue / 1.25); return; }
    }
    QGraphicsView::keyPressEvent(event);
}
void ImageCanvas::drawBackground(QPainter *painter, const QRectF &rect)
{
    const auto colors = ThemeManager::paletteFromSettings();
    painter->fillRect(rect, QColor(colors.background));
    QPixmap tile(24, 24);
    tile.fill(QColor(colors.secondaryBackground));
    QPainter pattern(&tile);
    pattern.fillRect(0, 0, 12, 12, QColor(colors.cardHover));
    pattern.fillRect(12, 12, 12, 12, QColor(colors.cardHover));
    pattern.end();
    painter->fillRect(sceneRect().intersected(rect), QBrush(tile));
}

ImageViewer::ImageViewer(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0); layout->setSpacing(10);
    auto *toolbarWrap = new QHBoxLayout;
    toolbarWrap->setContentsMargins(0, 0, 0, 0);
    auto *toolbar = new QFrame(this);
    toolbar->setObjectName("viewerToolbar");
    auto *bar = new QHBoxLayout(toolbar);
    bar->setContentsMargins(6, 4, 6, 4);
    bar->setSpacing(2);
    tools = bar;
    canvas = new ImageCanvas(this);
    canvas->setObjectName("imageCanvas");
    auto add = [&](const QString &label, const QString &description, auto callback) {
        auto *button = new QPushButton(label, toolbar);
        button->setObjectName("viewerToolButton");
        button->setAutoDefault(false);
        button->setAccessibleName(description);
        button->setToolTip(description);
        bar->addWidget(button);
        connect(button, &QPushButton::clicked, this, callback);
        return button;
    };
    add(QStringLiteral("适应窗口"), QStringLiteral("适应窗口  Ctrl+0"), [this] { canvas->fitImage(); });
    add(QStringLiteral("原始大小"), QStringLiteral("原始大小  Ctrl+1"), [this] { canvas->setZoom(1); });
    bar->addSpacing(6);
    auto *zoomOut = add(QStringLiteral("−"), QStringLiteral("缩小  Ctrl+−"), [this] { canvas->setZoom(canvas->zoom() / 1.25); });
    zoomOut->setFixedWidth(30);
    ratio = new QLabel("100%", toolbar); ratio->setObjectName("hintLabel"); ratio->setFixedWidth(50); ratio->setAlignment(Qt::AlignCenter); bar->addWidget(ratio);
    auto *zoomIn = add(QStringLiteral("+"), QStringLiteral("放大  Ctrl++"), [this] { canvas->setZoom(canvas->zoom() * 1.25); });
    zoomIn->setFixedWidth(30);
    toolbarWrap->addStretch();
    toolbarWrap->addWidget(toolbar);
    toolbarWrap->addStretch();
    layout->addLayout(toolbarWrap); layout->addWidget(canvas, 1);
    connect(canvas, &ImageCanvas::zoomChanged, this, [this](qreal zoom) { ratio->setText(QString::number(zoom * 100, 'f', zoom < 0.1 ? 1 : 0) + "%"); });
}
void ImageViewer::setImage(const QImage &image) { canvas->setImage(image); }
