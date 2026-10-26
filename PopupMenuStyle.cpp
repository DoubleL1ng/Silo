#include "PopupMenuStyle.h"
#include "ThemeManager.h"
#include <QMenu>
#include <QPainter>
#include <QStyleOption>

namespace {
constexpr qreal shadowMargin = 12;
constexpr qreal surfaceRadius = 9;
bool isMenu(const QWidget *widget) { return qobject_cast<const QMenu *>(widget) != nullptr; }
}

PopupMenuStyle::PopupMenuStyle() : QProxyStyle() {}

void PopupMenuStyle::polish(QWidget *widget)
{
    QProxyStyle::polish(widget);
    if (!isMenu(widget)) return;
    // Set before the native window is shown. Do not replace Qt::Popup, which
    // owns outside-click dismissal, focus restoration and submenu navigation.
    const auto flags = widget->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint;
    if (widget->windowFlags() != flags) widget->setWindowFlags(flags);
    widget->setAttribute(Qt::WA_TranslucentBackground);
    widget->setAttribute(Qt::WA_OpaquePaintEvent, false);
    widget->setAutoFillBackground(false);
}

void PopupMenuStyle::drawPrimitive(PrimitiveElement element, const QStyleOption *option,
                                  QPainter *painter, const QWidget *widget) const
{
    if (isMenu(widget)) {
        if (element == PE_FrameMenu || element == PE_Widget) return;
        if (element == PE_PanelMenu) {
            const auto colors = ThemeManager::paletteFromSettings();
            const QRectF bounds(option->rect);
            const QRectF surface = bounds.adjusted(shadowMargin, shadowMargin, -shadowMargin, -shadowMargin);
            if (surface.isEmpty()) return;
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            // Clear the repainted area so translucent shadow layers never build
            // up when the pointer moves between actions.
            painter->setCompositionMode(QPainter::CompositionMode_Source);
            painter->fillRect(bounds, Qt::transparent);
            painter->setCompositionMode(QPainter::CompositionMode_SourceOver);
            painter->setPen(Qt::NoPen);
            const bool dark = QColor(colors.secondaryBackground).lightnessF() < 0.5;
            for (int layer = 10; layer >= 1; --layer) {
                const qreal spread = layer * 0.85;
                const qreal weight = 1.0 - layer / 12.0;
                const int alpha = qRound((dark ? 20 : 13) * weight * weight);
                painter->setBrush(QColor(0, 0, 0, alpha));
                painter->drawRoundedRect(surface.adjusted(-spread, -spread, spread, spread).translated(0, 2),
                                         surfaceRadius + spread, surfaceRadius + spread);
            }
            painter->setPen(QPen(QColor(colors.border), 1));
            painter->setBrush(QColor(colors.secondaryBackground));
            painter->drawRoundedRect(surface.adjusted(0.5, 0.5, -0.5, -0.5), surfaceRadius, surfaceRadius);
            painter->restore();
            return;
        }
    }
    QProxyStyle::drawPrimitive(element, option, painter, widget);
}

void PopupMenuStyle::drawControl(ControlElement element, const QStyleOption *option,
                                QPainter *painter, const QWidget *widget) const
{
    // QMenu paints unused margins after its items; the platform's rectangular
    // fill must not cover our transparent corners or shadow.
    if (isMenu(widget) && element == CE_MenuEmptyArea) return;
    QProxyStyle::drawControl(element, option, painter, widget);
}

int PopupMenuStyle::pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const
{
    if (isMenu(widget) && (metric == PM_MenuPanelWidth || metric == PM_MenuHMargin || metric == PM_MenuVMargin))
        return 0; // QSS supplies the full shadow + content padding.
    return QProxyStyle::pixelMetric(metric, option, widget);
}

int PopupMenuStyle::styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget,
                             QStyleHintReturn *returnData) const
{
    if (isMenu(widget) && hint == SH_Menu_Mask) return 0;
    return QProxyStyle::styleHint(hint, option, widget, returnData);
}
