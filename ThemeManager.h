#pragma once

#include "AppSettings.h"

#include <QSettings>
#include <QString>
#include <QGuiApplication>
#include <QStyleHints>
#include <QColor>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

// 全局唯一的主题样式来源：主窗口、设置对话框、截图预览框都从这里取 QSS。
// 视觉基调对齐 Windows 11 Fluent Design：细边框、4-8px 圆角、柔和的悬停提亮。
namespace ThemeManager {

inline bool isLightModeValue(const QString &mode)
{
    return mode == QLatin1String("light") || (mode != QLatin1String("dark")
        && QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Dark);
}

inline QString normalizedMode(const QString &mode)
{
    const auto value = mode.trimmed().toLower();
    return value == "light" || value == "dark" ? value : QStringLiteral("system");
}

inline AppSettings::ThemePalette paletteForMode(const QString &mode)
{
#ifdef Q_OS_WIN
    HIGHCONTRASTW contrast{sizeof(HIGHCONTRASTW), 0, nullptr};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0)
        && (contrast.dwFlags & HCF_HIGHCONTRASTON)) {
        auto color = [](int role) { return QColor::fromRgb(GetRValue(GetSysColor(role)), GetGValue(GetSysColor(role)), GetBValue(GetSysColor(role))).name(); };
        auto palette = AppSettings::getLightThemePalette();
        palette.background = palette.secondaryBackground = palette.buttonBackground = color(COLOR_WINDOW);
        palette.text = color(COLOR_WINDOWTEXT); palette.secondaryText = color(COLOR_GRAYTEXT);
        palette.accent = palette.accentHover = palette.buttonHover = color(COLOR_HIGHLIGHT);
        palette.selected = palette.cardHover = palette.background;
        palette.error = palette.warning = palette.success = palette.text;
        palette.accentText = color(COLOR_HIGHLIGHTTEXT); palette.border = palette.scrollThumb = palette.text;
        return palette;
    }
#endif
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
    const auto preview = QGuiApplication::instance()->property("siloThemePreview");
    return paletteForMode(preview.isValid() ? preview.toString() : themeModeFromSettings());
}

// 弹出菜单样式单独成块：托盘菜单不在面板控件的后代链上，需要挂到 QApplication。
inline QString menuStyleSheet(const AppSettings::ThemePalette &palette)
{
    // PopupMenuStyle paints the translucent surface and rounded shadow.
    // Keep 12px for the shadow plus 5px between the surface and menu items.
    // Setting a QSS background/border here would bypass that surface painter.
    return QStringLiteral(
               "QMenu { color: %1; padding: 17px; font-family: 'Microsoft YaHei UI'; font-size: 14px; }"
               "QMenu::item { background: transparent; padding: 7px 24px 7px 10px; border-radius: 5px; margin: 1px 0px; }"
               "QMenu::item:selected { background-color: %3; color: %1; }"
               "QMenu::item:disabled { color: %4; }"
               "QMenu::separator { height: 1px; background-color: %2; margin: 4px 8px; }")
               .arg(palette.text, palette.border, palette.cardHover, palette.secondaryText);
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
               "QWidget { font-family: 'Microsoft YaHei UI'; font-size: 14px; color: %3; }"
               "QLabel { color: %3; background: transparent; border: none; }"
               "QLabel#hintLabel, QLabel#settingsDescription { color: %4; font-size: 12px; }"
               "QLabel#appTitle { font-size: 20px; font-weight: 600; }"
               "QLabel#historyTitle { font-size: 16px; font-weight: 600; }"
               "QLabel#settingsPageTitle, QLabel#detailTitle { font-size: 20px; font-weight: 600; }"
               "QLabel#sectionTitle { font-size: 16px; font-weight: 600; }"
               "QLabel#settingLabel { font-size: 14px; font-weight: 400; }"
               "QLabel#settingsNavTitle { font-size: 16px; font-weight: 600; }"
               "QLabel#hotkeySummary, QLabel#shortcutLabel { color: %4; font-size: 12px; }"

               "QPushButton { background-color: %5; color: %3; border: 1px solid %8;"
               " border-radius: 6px; padding: 0px 14px; min-height: 34px; font-size: 14px; }"
               "QPushButton:hover { background-color: %12; }"
               "QPushButton#viewerToolButton { background: transparent; border: 1px solid transparent; padding: 0 8px; min-height: 30px; color: %4; }"
               "QPushButton#viewerToolButton:hover { background: %7; color: %3; }"
               "QPushButton#viewerToolButton:focus { border-color: %9; }"
               "QPushButton#viewerToolButton:checked { background: %7; color: %9; border-color: transparent; }"
               "QPushButton#viewerToolButton:checked:focus { border-color: %9; }"
               "QPushButton#viewerToolButton:pressed { background: %7; color: %3; }"
               "QPushButton:pressed { background-color: %7; color: %3; }"
               "QPushButton:checked { background-color: %7; color: %9; border-color: %9; }"
               "QPushButton:disabled { color: %4; background-color: %5; }"
               "QPushButton:default, QPushButton#primaryButton { background-color: %9; color: %11; border: 1px solid %9; font-weight: 600; }"
               "QPushButton:default:hover { background-color: %10; border-color: %10; }"
               "QPushButton:default:pressed { background-color: %9; color: %11; }"
               "QPushButton[accent=\"true\"] { background-color: %9; color: %11;"
               " border: 1px solid %9; font-weight: 600; }"
               "QPushButton[accent=\"true\"]:hover { background-color: %10; }"
               "QPushButton[accent=\"true\"]:pressed { background-color: %9; color: %11; }"
               "QPushButton#captureActionButton { padding: 0px 8px; min-height: 38px; max-height: 38px; font-size: 14px;"
               " font-weight: 600; border-radius: 8px; }"

               "QToolButton { background-color: %5; color: %3; border: 1px solid %8; border-radius: 6px; padding: 3px 7px; min-height: 24px; }"
               "QToolButton:hover { background-color: %12; }"
               "QToolButton:focus, QPushButton:focus { border: 1px solid %9; }"
               "QToolButton#topActionButton { background-color: transparent; color: %3;"
               " border: 1px solid transparent; border-radius: 6px; padding: 0px; min-width: 30px; min-height: 30px;"
               " font-size: 14px; }"
               "QToolButton#topActionButton:hover { background-color: %12; }"
               "QToolButton#topActionButton:checked { background-color: %7; border: 1px solid transparent; }"
               "QToolButton#topActionButton:focus { border: 1px solid %9; }"
               "QToolButton#topActionButton:pressed { background-color: %7; }"
               "QToolButton#topActionButton:disabled { color: %4; background-color: transparent; }"

               "QToolButton#advancedToggle { background: transparent; border: 1px solid transparent; padding: 4px 6px; color: %4; font-size: 12px; }"
               "QToolButton#advancedToggle:focus { border-color: %9; }"
               "QToolButton#advancedToggle:hover { color: %3; }"
               "QWidget#historyDivider { background-color: %8; border: none; border-radius: 2px; }"

               "QLineEdit, QComboBox, QSpinBox, QKeySequenceEdit {"
               " background-color: %2; color: %3; border: 1px solid %8;"
               " border-radius: 6px;"
               " min-height: 32px; padding: 0px 10px; font-size: 14px;"
               " selection-background-color: %9; selection-color: %11; }"
               "QSpinBox { min-height: 32px; max-height: 32px; padding: 0px 8px; }"
               "QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QKeySequenceEdit:disabled { color: %4; background: %1; border-color: %8; }"
               "QKeySequenceEdit QLineEdit { border: none; background: transparent; padding: 0; min-height: 26px; }"
               "QLineEdit:hover, QComboBox:hover, QSpinBox:hover, QKeySequenceEdit:hover {"
               " border-color: %4; }"
               "QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QKeySequenceEdit:focus {"
               " border: 1px solid %9; }"
               "QComboBox { padding-right: 28px; }"
               "QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: top right; border: none; width: 28px; }"
               "QComboBox::down-arrow { image: url(:/icons/chevron_down.svg); width: 12px; height: 12px; }"
               "QComboBox QAbstractItemView { background-color: %2; color: %3; padding: 4px;"
               " border: 1px solid %8; selection-background-color: %12;"
               " selection-color: %3; outline: none; }"
               "QComboBox QAbstractItemView::item { min-height: 30px; padding: 2px 8px; }"
               "QSlider { min-height: 24px; }"
               "QSlider::groove:horizontal { height: 3px; background: %8; border-radius: 1px; }"
               "QSlider::sub-page:horizontal { background: %9; border-radius: 2px; }"
               "QSlider::handle:horizontal { background: %9; border: 2px solid %2; width: 10px; height: 10px; margin: -6px 0; border-radius: 7px; }"
               "QLabel#feedbackToast { color: %3; background: %2; border: 1px solid %8; border-radius: 8px; padding: 8px 12px; }"

               "QCheckBox { color: %3; spacing: 8px; font-size: 14px; min-height: 24px; background: transparent; }"
               "QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid %4;"
               " border-radius: 4px; background-color: %2; }"
               "QCheckBox::indicator:hover { border: 1px solid %3; }"
               "QCheckBox::indicator:checked { background-color: %9; border: 1px solid %9;"
               " image: url(:/icons/check_white.svg); }"

               "QTextEdit, QPlainTextEdit { background-color: %2; color: %3; border: 1px solid %8; border-radius: 8px; padding: 10px; selection-background-color: %9; selection-color: %11; }"
               "QListView, QListWidget { background-color: transparent; border: none; outline: none;"
               " padding: 0px; font-size: 14px; color: %3; }"
               "QListWidget::item { padding: 8px; min-height: 20px; border-radius: 6px; }"
               "QListWidget::item:selected { background: %9; color: %11; }"
               "QListWidget#settingsNavigation { padding: 0; font-size: 14px; }"
               "QListWidget#settingsNavigation::item { padding: 7px 12px; min-height: 22px; margin: 2px 0; border-radius: 7px; border: 1px solid transparent; }"
               "QListWidget#settingsNavigation::item:hover { background: %12; }"
               "QListWidget#settingsNavigation::item:selected { background: %7; color: %9; font-weight: 600; }"

               "QToolTip { background-color: %2; color: %3; border: 1px solid %8; padding: 4px 7px; font-size: 12px; }"

               "QScrollBar:vertical { background: transparent; width: 7px; margin: 3px 1px 3px 1px; }"
               "QScrollBar::handle:vertical { background-color: %13; border-radius: 2px;"
               " min-height: 36px; }"
               "QScrollBar::handle:vertical:hover { background-color: %14; }"
               "QScrollBar:horizontal { background: transparent; height: 7px; margin: 1px 3px 1px 3px; }"
               "QScrollBar::handle:horizontal { background-color: %13; border-radius: 2px;"
               " min-width: 36px; }"
               "QScrollBar::handle:horizontal:hover { background-color: %14; }"
               "QScrollBar::add-line, QScrollBar::sub-line { background: none; border: none;"
               " width: 0; height: 0; }"
               "QScrollBar::add-page, QScrollBar::sub-page { background: none; }"
               "QFrame#settingsSection { background: %2; border: 1px solid transparent; border-radius: 10px; }"
               "QFrame#settingsSeparator { background: %8; border: none; min-height: 1px; max-height: 1px; }"
               "QWidget#settingsFooter { background: %1; border: none; }"
               "QWidget#settingsPageBody { background: transparent; }"),
               palette) +
        menuStyleSheet(palette) + QStringLiteral(
            "QLabel#errorLabel { color: %1; font-size: 12px; }"
            "QPushButton#dangerButton { color: %1; }"
            "QPushButton#primaryButton:hover { background: %2; }").arg(palette.error, palette.accentHover);
}

inline QString expandedPanelStyleSheet(const AppSettings::ThemePalette &palette)
{
    return QStringLiteral(
               "#centralWidget { background-color: %1; border: 1px solid %2; border-radius: 12px; }")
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
               "QScrollArea, QStackedWidget { background: transparent; border: none; }"
               "QGroupBox { border: none; margin-top: 0px; padding-top: 2px; color: %2; }"
               "QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left;"
               " left: 2px; padding: 0 0 6px 0; font-size: 16px; font-weight: 600; color: %2; }"
               "QDialogButtonBox QPushButton { min-width: 96px; min-height: 20px; }")
               .arg(palette.background, palette.text) +
           controlsStyleSheet(palette);
}

} // namespace ThemeManager
