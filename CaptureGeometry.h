#pragma once
#include <QRect>
#include <QSize>
#include <cmath>

// Input is overlay-local logical geometry. The virtual desktop origin is removed once by the caller.
inline QRect capturePixelRect(const QRectF &selection, const QSize &logicalSize, const QSize &pixels)
{
    if (logicalSize.isEmpty()) return {};
    if (selection.normalized().isEmpty()) return {};
    const qreal sx = qreal(pixels.width()) / logicalSize.width();
    const qreal sy = qreal(pixels.height()) / logicalSize.height();
    const auto normalized = selection.normalized();
    const int x = int(std::floor(normalized.left() * sx));
    const int y = int(std::floor(normalized.top() * sy));
    const int right = int(std::ceil((normalized.left() + normalized.width()) * sx));
    const int bottom = int(std::ceil((normalized.top() + normalized.height()) * sy));
    return QRect(x, y, right - x, bottom - y).intersected(QRect(QPoint(), pixels));
}
