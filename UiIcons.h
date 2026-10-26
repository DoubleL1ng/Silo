#pragma once
#include <QCache>
#include <QFile>
#include <QIcon>
#include <QPainter>
#include <QSvgRenderer>

inline QIcon tintedIcon(const QString &name, const QString &color, qreal dpr, int size = 18) {
    static QCache<QString, QIcon> cache(64);
    const auto key = name + color + QString::number(size) + ':' + QString::number(dpr);
    if (auto *icon = cache.object(key)) return *icon;
    QFile file(":/icons/" + name + ".svg"); if (!file.open(QIODevice::ReadOnly)) return {};
    auto svg = file.readAll(); svg.replace("currentColor", color.toUtf8());
    const int pixelSize = qMax(1, qRound(size * dpr));
    QSvgRenderer renderer(svg); QPixmap pixels(pixelSize, pixelSize); pixels.fill(Qt::transparent);
    // Rasterize into physical pixels before assigning DPR. Otherwise the SVG
    // renderer's default device bounds get scaled again and crop the icon.
    QPainter painter(&pixels); painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(0, 0, pixelSize, pixelSize)); painter.end();
    pixels.setDevicePixelRatio(dpr);
    QIcon icon(pixels); cache.insert(key, new QIcon(icon)); return icon;
}
