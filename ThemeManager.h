#pragma once

#include "AppSettings.h"

#include <QSettings>
#include <QString>

// 全局唯一的主题样式来源：主窗口、设置对话框、截图预览框都从这里取 QSS。
// 视觉基调对齐 Windows 11 Fluent Design：细边框、4-8px 圆角、柔和的悬停提亮。
namespace ThemeManager {

inline bool isLightModeValue(const QString &mode)
{
    return mode.trimmed().toLower() == QLatin1String("light");
}

inline QString normalizedMode(const QString &mode)
{
    return isLightModeValue(mode) ? QStringLiteral("light") : QStringLiteral("dark");
}

inline AppSettings::ThemePalette paletteForMode(const QString &mode)
{
    return isLightModeValue(mode) ? AppSettings::getLightThemePalette()
                                  : AppSettings::getDarkThemePalette();
}

inline QString themeModeFromSettings()
{
    const QSettings settings = AppSettings::createSettings();
    return normalizedMode(settings.value(AppSettings::kThemeMode, AppSettings::kDefaultThemeMode)
                               .toString());
}

inline AppSettings::ThemePalette paletteFromSettings()
{
    return paletteForMode(themeModeFromSettings());
}

// 弹出菜单样式单独成块：托盘菜单不在面板控件的后代链上，需要挂到 QApplication。
inline QString menuStyleSheet(const AppSettings::ThemePalette &palette)
{
    return QStringLiteral(
               "QMenu { background-color: %1; color: %2; border: 1px solid %3;"
               " border-radius: 8px; padding: 4px; }"
               "QMenu::item { padding: 6px 20px 6px 12px; border-radius: 4px; margin: 1px 3px; }"
               "QMenu::item:selected { background-color: %4; color: %2; }"
               "QMenu::item:disabled { color: %5; }"
               "QMenu::separator { height: 1px; background-color: %3; margin: 4px 8px; }")
               .arg(palette.secondaryBackground,
                    palette.text,
                    palette.border,
                    palette.cardHover,
                    palette.secondaryText);
}

// 按 %1..%14 令牌显式替换调色板。不能用 QString::arg 链式填充：
// 未被引用的占位符会让后续值整体错位（Qt 的 arg 只替换"当前存在的最小号"占位符）。
inline QString applyPaletteTokens(QString qss, const AppSettings::ThemePalette &p)
{
    qss.replace(QStringLiteral("%14"), p.scrollThumbHover);
    qss.replace(QStringLiteral("%13"), p.scrollThumb);
    qss.replace(QStringLiteral("%12"), p.cardHover);
    qss.replace(QStringLiteral("%11"), p.accentText);
    qss.replace(QStringLiteral("%10"), p.accentHover);
    qss.replace(QStringLiteral("%9"), p.accent);
    qss.replace(QStringLiteral("%8"), p.border);
    qss.replace(QStringLiteral("%7"), p.buttonPressed);
    qss.replace(QStringLiteral("%6"), p.buttonHover);
    qss.replace(QStringLiteral("%5"), p.buttonBackground);
    qss.replace(QStringLiteral("%4"), p.secondaryText);
    qss.replace(QStringLiteral("%3"), p.text);
    qss.replace(QStringLiteral("%2"), p.secondaryBackground);
    qss.replace(QStringLiteral("%1"), p.background);
    return qss;
}

// 占位符顺序：%1 background %2 secondaryBackground %3 text %4 secondaryText
// %5 buttonBackground %6 buttonHover %7 buttonPressed %8 border %9 accent
// %10 accentHover %11 accentText %12 cardHover %13 scrollThumb %14 scrollThumbHover
inline QString controlsStyleSheet(const AppSettings::ThemePalette &palette)
{
    return applyPaletteTokens(QStringLiteral(
               "QLabel { color: %3; font-size: 14px; }"
               "QLabel#hintLabel { color: %4; font-size: 12px; }"
               "QLabel#appTitle { color: %3; font-size: 16px; font-weight: 600; }"

               "QPushButton { background-color: %5; color: %3; border: 1px solid %8;"
               " border-radius: 4px; padding: 7px 16px; min-height: 20px; font-size: 14px; }"
               "QPushButton:hover { background-color: %12; }"
               "QPushButton:pressed { background-color: %7; color: %4; }"
               "QPushButton:disabled { color: %4; background-color: %5; }"
               "QPushButton:default { background-color: %9; color: %11; border: 1px solid %9; }"
               "QPushButton:default:hover { background-color: %10; }"
               "QPushButton:default:pressed { background-color: %9; color: %11; }"
               "QPushButton[accent=\"true\"] { background-color: %9; color: %11;"
               " border: 1px solid %9; font-weight: 600; }"
               "QPushButton[accent=\"true\"]:hover { background-color: %10; }"
               "QPushButton[accent=\"true\"]:pressed { background-color: %9; color: %11; }"
               "QPushButton#captureActionButton { padding: 9px 12px; font-size: 15px;"
               " font-weight: 600; border-radius: 6px; }"

               "QToolButton#topActionButton { background-color: transparent; color: %3;"
               " border: none; border-radius: 4px; min-width: 26px; min-height: 26px;"
               " max-width: 26px; max-height: 26px; font-size: 14px; }"
               "QToolButton#topActionButton:hover { background-color: %12; }"
               "QToolButton#topActionButton:checked { background-color: %2; }"
               "QToolButton#topActionButton:pressed { background-color: %7; }"
               "QToolButton#topActionButton:disabled { color: %4; background-color: transparent; }"

               "QWidget#historyDivider { background-color: %4; border: none; border-radius: 2px; }"

               "QLineEdit, QComboBox, QSpinBox, QKeySequenceEdit {"
               " background-color: %2; color: %3; border: 1px solid %8;"
               " border-bottom: 1px solid %4; border-radius: 4px;"
               " min-height: 20px; padding: 2px 7px; font-size: 14px;"
               " selection-background-color: %9; selection-color: %11; }"
               "QLineEdit:hover, QComboBox:hover, QSpinBox:hover, QKeySequenceEdit:hover {"
               " border-bottom: 1px solid %3; }"
               "QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QKeySequenceEdit:focus {"
               " border: 1px solid %8; border-bottom: 2px solid %9; }"
               "QComboBox::drop-down { border: none; width: 26px; }"
               "QComboBox QAbstractItemView { background-color: %2; color: %3;"
               " border: 1px solid %8; selection-background-color: %12;"
               " selection-color: %3; outline: none; }"
               "QSpinBox::up-button { display: none; }"
               "QSpinBox::down-button { display: none; }"

               "QCheckBox { color: %3; spacing: 8px; font-size: 14px; min-height: 22px; }"
               "QCheckBox::indicator { width: 18px; height: 18px; border: 1px solid %4;"
               " border-radius: 4px; background-color: %2; }"
               "QCheckBox::indicator:hover { border: 1px solid %3; }"
               "QCheckBox::indicator:checked { background-color: %9; border: 1px solid %9;"
               " image: url(:/icons/check_white.svg); }"

               "QListWidget { background-color: transparent; border: none; outline: none;"
               " padding: 4px; font-size: 14px; color: %3; }"

               "QToolTip { background-color: %2; color: %3; border: 1px solid %8; }"

               "QScrollBar:vertical { background: transparent; width: 12px; margin: 2px 2px 2px 3px; }"
               "QScrollBar::handle:vertical { background-color: %13; border-radius: 3px;"
               " min-height: 40px; }"
               "QScrollBar::handle:vertical:hover { background-color: %14; }"
               "QScrollBar:horizontal { background: transparent; height: 12px; margin: 3px 2px 2px 2px; }"
               "QScrollBar::handle:horizontal { background-color: %13; border-radius: 3px;"
               " min-width: 40px; }"
               "QScrollBar::handle:horizontal:hover { background-color: %14; }"
               "QScrollBar::add-line, QScrollBar::sub-line { background: none; border: none;"
               " width: 0; height: 0; }"
               "QScrollBar::add-page, QScrollBar::sub-page { background: none; }"),
               palette) +
        menuStyleSheet(palette);
}

inline QString expandedPanelStyleSheet(const AppSettings::ThemePalette &palette)
{
    return QStringLiteral(
               "#centralWidget { background-color: %1; border: 1px solid %2; border-radius: 8px; }")
               .arg(palette.background, palette.border) +
           controlsStyleSheet(palette);
}

inline QString dockStripStyleSheet(const AppSettings::ThemePalette &palette,
                                   const QString &stripColor,
                                   int stripBorderRadius)
{
    return QStringLiteral(
               "#centralWidget { background-color: %1; border: 1px solid %2; border-radius: %3px; }")
               .arg(stripColor)
               .arg(palette.border)
               .arg(stripBorderRadius) +
           controlsStyleSheet(palette);
}

// 通用对话框（设置、截图预览等）样式，跟随当前主题。
inline QString dialogStyleSheet(const AppSettings::ThemePalette &palette)
{
    return QStringLiteral(
               "QDialog { background-color: %1; color: %2; }"
               "QGroupBox { border: none; margin-top: 0px; padding-top: 2px; color: %2; }"
               "QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left;"
               " left: 2px; padding: 0 0 6px 0; font-size: 15px; font-weight: 600; color: %2; }"
               "QDialogButtonBox QPushButton { min-width: 96px; min-height: 20px; }")
               .arg(palette.background, palette.text) +
           controlsStyleSheet(palette);
}

} // namespace ThemeManager
