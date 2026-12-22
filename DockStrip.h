#pragma once
#include <QWidget>
#include <QPainter>
#include <QEnterEvent>

class DockStrip : public QWidget {
public:
    DockStrip() : QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool) {
        setAttribute(Qt::WA_TranslucentBackground); setMouseTracking(true); setObjectName("dockStrip");
        setAccessibleName(QStringLiteral("侧影停靠条"));
    }
    QColor color, hoverColor, border;
    int radius = 3;
    bool hovered = false;
protected:
    void enterEvent(QEnterEvent *event) override { hovered = true; update(); QWidget::enterEvent(event); }
    void leaveEvent(QEvent *event) override { hovered = false; update(); QWidget::leaveEvent(event); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        const QColor fill = hovered && hoverColor.isValid() ? hoverColor : color;
        p.setPen(hovered && hoverColor.isValid() ? QPen(hoverColor.darker(115), 1) : QPen(border, 1));
        p.setBrush(fill);
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), radius, radius);
    }
};
