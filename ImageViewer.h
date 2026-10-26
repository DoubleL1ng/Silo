#pragma once
#include <QGraphicsView>
#include <QWidget>
#include <QImage>

class QLabel;
class QHBoxLayout;
class ImageCanvas : public QGraphicsView {
    Q_OBJECT
public:
    explicit ImageCanvas(QWidget *parent = nullptr);
    void setImage(const QImage &image);
    void fitImage();
    void setZoom(qreal value, QPoint anchor = {});
    qreal zoom() const { return scaleValue; }
    bool hasImage() const { return imageSize.isValid(); }
signals:
    void zoomChanged(qreal value);
protected:
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void drawBackground(QPainter *painter, const QRectF &rect) override;
    bool event(QEvent *event) override;
private:
    QSize imageSize;
    qreal scaleValue = 1;
    bool fitting = true;
    bool adjusting = false;
    void applyScale();
};

class ImageViewer : public QWidget {
    Q_OBJECT
public:
    explicit ImageViewer(QWidget *parent = nullptr);
    void setImage(const QImage &image);
    ImageCanvas *canvas;
    QHBoxLayout *tools;
private:
    QLabel *ratio;
};
