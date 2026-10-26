#pragma once
#include <QWidget>
#include <QPainter>

class DockStrip : public QWidget {
public:
    DockStrip() : QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool) {
        setAttribute(Qt::WA_TranslucentBackground); setMouseTracking(true); setObjectName("dockStrip");
        setAccessibleName(QStringLiteral("侧影停靠条"));
    }
    QColor color, border;
    int radius = 3;
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing); p.setPen(border); p.setBrush(color);
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
    }
};
