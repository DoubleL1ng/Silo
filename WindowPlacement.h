#pragma once
#include "ThemeManager.h"
#include <QApplication>
#include <QCursor>
#include <QScreen>
#include <QWidget>

inline QRect activeWorkArea()
{
    auto *screen = QApplication::screenAt(QCursor::pos());
    if (!screen) screen = QApplication::primaryScreen();
    return screen ? screen->availableGeometry() : QRect(0, 0, 1024, 768);
}
inline void placeWindow(QWidget *window, QSize preferred, const QByteArray &geometry = {})
{
    const auto work = activeWorkArea().adjusted(16, 16, -16, -16);
    window->setMinimumSize(qMin(400, work.width()), qMin(280, work.height()));
    window->resize(preferred.boundedTo(work.size()));
    if (!geometry.isEmpty()) window->restoreGeometry(geometry);
    QRect rect = window->geometry();
    rect.setSize(rect.size().boundedTo(work.size()));
    bool visible = false;
    for (auto *screen : QApplication::screens()) if (screen->availableGeometry().contains(rect)) visible = true;
    if (!visible || geometry.isEmpty()) rect.moveCenter(work.center());
    window->setGeometry(rect);
    ThemeManager::applyNativeFrame(window, ThemeManager::paletteFromSettings());
}
