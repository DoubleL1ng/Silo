#pragma once

#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QtGlobal>

namespace AppSettings {
inline const QString kOrganization = QStringLiteral("Silo");
inline const QString kApplication = QStringLiteral("Silo");

inline const QString kCaptureHotkey = QStringLiteral("shortcuts/capture");
inline const QString kCaptureDirectToHistory = QStringLiteral("capture/directToHistory");
inline const QString kSavePath = QStringLiteral("savePath");
inline const QString kSaveFormat = QStringLiteral("saveFormat");
inline const QString kHideSidebar = QStringLiteral("hideSidebar");
inline const QString kHistoryMaxItems = QStringLiteral("history/maxItems");
inline const QString kSidebarPinned = QStringLiteral("sidebar/pinned");
inline const QString kDockStripWidth = QStringLiteral("dock/stripWidth");
inline const QString kDockStripHeight = QStringLiteral("dock/stripHeight");
inline const QString kDockStripBorderRadius = QStringLiteral("dock/stripBorderRadius");
inline const QString kDockStripAllowDrag = QStringLiteral("dock/allowDrag");
inline const QString kDockStripTop = QStringLiteral("dock/stripTop");
inline const QString kThemeMode = QStringLiteral("ui/themeMode");
inline const QString kGitHubUrl = QStringLiteral("https://github.com/DoubleL1ng/Silo");

inline const QString kDefaultCaptureHotkey = QStringLiteral("Ctrl+Shift+A");
inline constexpr bool kDefaultCaptureDirectToHistory = false;
inline const QString kDefaultSaveFormat = QStringLiteral("PNG");
inline constexpr bool kDefaultHideSidebar = true;
inline constexpr bool kDefaultSidebarPinned = false;
inline constexpr int kDefaultHistoryMaxItems = 30;
inline constexpr int kMinHistoryMaxItems = 1;
inline constexpr int kMaxHistoryMaxItems = 200;
inline constexpr int kDockTriggerWidth = 6;
inline constexpr int kDockTriggerHeight = 84;
inline constexpr int kSidebarRightMargin = 20;
inline constexpr int kDefaultDockStripWidth = 6;
inline constexpr int kDefaultDockStripHeight = 84;
inline constexpr int kDefaultDockStripBorderRadius = 3;
inline constexpr bool kDefaultDockStripAllowDrag = true;
inline constexpr int kDefaultDockStripTop = -1;
inline constexpr int kMinDockStripWidth = 4;
inline constexpr int kMaxDockStripWidth = 20;
inline constexpr int kMinDockStripHeight = 40;
inline constexpr int kMaxDockStripHeight = 140;
inline constexpr int kMinDockStripBorderRadius = 0;
inline constexpr int kMaxDockStripBorderRadius = 10;
inline const QString kAutoDockDelayMs = QStringLiteral("dock/autoHideDelayMs");
inline constexpr int kDefaultAutoDockDelayMs = 500;
inline constexpr int kMinAutoDockDelayMs = 0;
inline constexpr int kMaxAutoDockDelayMs = 5000;
inline const QString kDefaultThemeMode = QStringLiteral("dark");
inline constexpr int kSidebarAnimationDurationMs = 180;
inline constexpr int kEdgeCheckIntervalMs = 280;
inline constexpr int kSidebarExpandDebounceMs = 250;
inline constexpr int kTrayRevealHoldMs = 3000;
inline constexpr int kPreCaptureDelayMs = 60;

inline QSettings createSettings()
{
    return QSettings(kOrganization, kApplication);
}

inline QString defaultSavePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
}

inline QString normalizeSavePath(QString path)
{
    path = path.trimmed();
    if (path.isEmpty()) {
        path = defaultSavePath();
    }
    return QDir::cleanPath(path);
}

inline QString normalizeSaveFormat(const QString &format)
{
    const QString upper = format.trimmed().toUpper();
    if (upper == QStringLiteral("JPG") || upper == QStringLiteral("JPEG")) {
        return QStringLiteral("JPG");
    }
    return QStringLiteral("PNG");
}

inline int normalizeHistoryMaxItems(int value)
{
    return qBound(kMinHistoryMaxItems, value, kMaxHistoryMaxItems);
}

inline int normalizeAutoDockDelay(int value)
{
    return qBound(kMinAutoDockDelayMs, value, kMaxAutoDockDelayMs);
}

struct ThemePalette {
    QString background;
    QString secondaryBackground;
    QString text;
    QString secondaryText;
    QString buttonBackground;
    QString buttonHover;
    QString buttonPressed;
    QString border;
    QString accent;
    QString accentHover;
    QString accentText;
    QString cardHover;
    QString scrollThumb;
    QString scrollThumbHover;
};

inline ThemePalette getDarkThemePalette()
{
    // Windows 11 深色 Fluent 令牌
    return {
        QStringLiteral("#202020"),   // background（面板底色）
        QStringLiteral("#2D2D2D"),   // secondaryBackground（卡片/输入框）
        QStringLiteral("#FFFFFF"),   // text
        QStringLiteral("#A6A6A6"),   // secondaryText
        QStringLiteral("#2D2D2D"),   // buttonBackground
        QStringLiteral("#333333"),   // buttonHover
        QStringLiteral("#282828"),   // buttonPressed
        QStringLiteral("#393939"),   // border
        QStringLiteral("#4CC2FF"),   // accent
        QStringLiteral("#63CAFF"),   // accentHover
        QStringLiteral("#0A0A0A"),   // accentText
        QStringLiteral("#353535"),   // cardHover
        QStringLiteral("#59FFFFFF"), // scrollThumb
        QStringLiteral("#8CFFFFFF")  // scrollThumbHover
    };
}

inline ThemePalette getLightThemePalette()
{
    // Windows 11 浅色 Fluent 令牌
    return {
        QStringLiteral("#F5F6F8"),   // background（面板底色）
        QStringLiteral("#FFFFFF"),   // secondaryBackground（卡片/输入框）
        QStringLiteral("#1A1A1A"),   // text
        QStringLiteral("#666666"),   // secondaryText
        QStringLiteral("#FBFBFB"),   // buttonBackground
        QStringLiteral("#F2F2F2"),   // buttonHover
        QStringLiteral("#E5E5E5"),   // buttonPressed
        QStringLiteral("#DEDEDE"),   // border
        QStringLiteral("#005FB8"),   // accent
        QStringLiteral("#1A6CC4"),   // accentHover
        QStringLiteral("#FFFFFF"),   // accentText
        QStringLiteral("#F0F0F0"),   // cardHover
        QStringLiteral("#66000000"), // scrollThumb
        QStringLiteral("#99000000")  // scrollThumbHover
    };
}
} // namespace AppSettings
