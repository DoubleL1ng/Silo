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
inline const QString kApplicationsHotkey = QStringLiteral("shortcuts/applications");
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
inline constexpr int kDefaultDockStripHeight = 64;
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
inline constexpr int kDefaultAutoDockDelayMs = 650;
inline constexpr int kMinAutoDockDelayMs = 0;
inline constexpr int kMaxAutoDockDelayMs = 5000;
inline const QString kDefaultThemeMode = QStringLiteral("system");
inline constexpr int kSidebarAnimationDurationMs = 180;
inline constexpr int kEdgeCheckIntervalMs = 280;
inline constexpr int kSidebarExpandDebounceMs = 250;
inline constexpr int kTrayRevealHoldMs = 3000;
inline constexpr int kPreCaptureDelayMs = 60;

inline QSettings createSettings()
{
    const QString isolated = qEnvironmentVariable("SILO_DATA_DIR");
    if (!isolated.isEmpty()) return QSettings(QDir(isolated).filePath("settings.ini"), QSettings::IniFormat);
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
    QString selected;
    QString error;
    QString warning;
    QString success;
};

inline ThemePalette getDarkThemePalette()
{
    // Windows 11 深色 Fluent 令牌
    return {
        QStringLiteral("#1B1B1D"),   // background（面板底色）
        QStringLiteral("#242426"),   // secondaryBackground（卡片/输入框）
        QStringLiteral("#F2F2F3"),   // text
        QStringLiteral("#A7A7AC"),   // secondaryText
        QStringLiteral("#29292C"),   // buttonBackground
        QStringLiteral("#333336"),   // buttonHover
        QStringLiteral("#303033"),   // buttonPressed
        QStringLiteral("#363639"),   // border
        QStringLiteral("#89B4FA"),   // accent
        QStringLiteral("#A0C5FF"),   // accentHover
        QStringLiteral("#10213B"),   // accentText
        QStringLiteral("#2D2D30"),   // cardHover
        QStringLiteral("#57575D"), // scrollThumb
        QStringLiteral("#787880"), // scrollThumbHover
        QStringLiteral("#2C384D"), QStringLiteral("#FFB4AB"),
        QStringLiteral("#FFD479"), QStringLiteral("#86D6A0")
    };
}

inline ThemePalette getLightThemePalette()
{
    // Windows 11 浅色 Fluent 令牌
    return {
        QStringLiteral("#F6F7F9"),   // background（面板底色）
        QStringLiteral("#FFFFFF"),   // secondaryBackground（卡片/输入框）
        QStringLiteral("#242831"),   // text
        QStringLiteral("#626B79"),   // secondaryText
        QStringLiteral("#FFFFFF"),   // buttonBackground
        QStringLiteral("#F1F3F6"),   // buttonHover
        QStringLiteral("#E9EDF3"),   // buttonPressed
        QStringLiteral("#E3E6EC"),   // border
        QStringLiteral("#3067D6"),   // accent
        QStringLiteral("#2458C0"),   // accentHover
        QStringLiteral("#FFFFFF"),   // accentText
        QStringLiteral("#F5F7FB"),   // cardHover
        QStringLiteral("#C4CAD4"), // scrollThumb
        QStringLiteral("#9BA8BA"), // scrollThumbHover
        QStringLiteral("#EEF3FC"), QStringLiteral("#B42318"),
        QStringLiteral("#8A5700"), QStringLiteral("#196B36")
    };
}
} // namespace AppSettings
