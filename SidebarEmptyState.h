#pragma once
#include "UiIcons.h"
#include <QEvent>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

class SidebarEmptyState final : public QWidget {
public:
    explicit SidebarEmptyState(QWidget *parent) : QWidget(parent)
    {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(8, 8, 8, 8);
        layout->setSpacing(6);
        layout->addStretch(4);
        symbol = new QLabel(this);
        symbol->setFixedSize(40, 40);
        symbol->setAlignment(Qt::AlignCenter);
        layout->addWidget(symbol, 0, Qt::AlignHCenter);
        title = new QLabel(this);
        title->setObjectName("emptyTitle");
        hint = new QLabel(this);
        hint->setObjectName("hintLabel");
        for (auto *label : {title, hint}) {
            label->setAlignment(Qt::AlignCenter);
            label->setWordWrap(true);
            layout->addWidget(label);
        }
        action = new QPushButton(this);
        action->setObjectName("emptyAction");
        layout->addWidget(action, 0, Qt::AlignHCenter);
        layout->addStretch(6);
    }
    void setContent(const QString &icon, const QString &heading, const QString &description = {}, const QString &button = {})
    {
        if (iconName != icon) { iconName = icon; updateSymbol(); }
        title->setText(heading);
        hint->setText(description);
        hint->setVisible(!description.isEmpty());
        action->setText(button);
        action->setVisible(!button.isEmpty());
    }
    void setTint(const QString &color) { tint = color; updateSymbol(); }
    QPushButton *action;
protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::DevicePixelRatioChange) updateSymbol();
        return QWidget::event(event);
    }
private:
    void updateSymbol()
    {
        if (iconName.isEmpty() || tint.isEmpty()) return;
        const auto ratio = devicePixelRatioF();
        symbol->setPixmap(tintedIcon(iconName, tint, ratio, 32).pixmap(QSize(32, 32), ratio));
    }
    QLabel *symbol, *title, *hint;
    QString iconName, tint;
};
