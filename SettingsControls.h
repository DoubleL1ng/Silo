#pragma once
#include "ThemeManager.h"
#include <QCheckBox>
#include <QEnterEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QSpinBox>
#include <QWheelEvent>

// QCheckBox keeps the existing checked/toggled API, keyboard behavior and
// accessible checked state. Only its visual indicator and hit area change.
class SettingsToggle : public QCheckBox {
public:
    explicit SettingsToggle(QWidget *parent = nullptr) : QCheckBox(parent) {
        setFixedSize(44, 32);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
    }
    QSize sizeHint() const override { return QSize(44, 32); }
protected:
    bool hitButton(const QPoint &point) const override { return rect().contains(point); }
    void enterEvent(QEnterEvent *event) override { QCheckBox::enterEvent(event); update(); }
    void leaveEvent(QEvent *event) override { QCheckBox::leaveEvent(event); update(); }
    void paintEvent(QPaintEvent *) override {
        const auto colors = ThemeManager::paletteFromSettings();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) painter.setOpacity(0.45);
        const QRectF track(4, 6, 36, 20);
        const QColor fill(isChecked()
            ? (underMouse() ? colors.accentHover : colors.accent)
            : (underMouse() ? colors.buttonHover : colors.secondaryBackground));
        painter.setPen(QPen(QColor(isChecked() ? colors.accent : colors.secondaryText), 1));
        painter.setBrush(fill);
        painter.drawRoundedRect(track, 10, 10);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(isChecked() ? colors.accentText : colors.secondaryText));
        painter.drawEllipse(QRectF(isChecked() ? 24 : 8, 10, 12, 12));
        if (hasFocus()) {
            painter.setPen(QPen(QColor(colors.accent), 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(1, 3, 42, 26), 13, 13);
        }
    }
};

class CommitSpinBox : public QSpinBox {
public:
    explicit CommitSpinBox(QWidget *parent = nullptr) : QSpinBox(parent) {
        setButtonSymbols(QAbstractSpinBox::NoButtons);
        setKeyboardTracking(false);
        setFixedSize(80, 34);
        setFocusPolicy(Qt::StrongFocus);
    }
protected:
    void wheelEvent(QWheelEvent *event) override {
        if (!hasFocus()) { event->ignore(); return; }
        QSpinBox::wheelEvent(event);
    }
    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            interpretText(); emit editingFinished(); event->accept(); return;
        }
        QSpinBox::keyPressEvent(event);
    }
};
