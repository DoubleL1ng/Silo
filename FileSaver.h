#pragma once

#include "AppSettings.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QPixmap>
#include <QSettings>
#include <QString>

// 截图落盘的统一入口（MainWindow 与 CaptureTool 共用）。
namespace FileSaver {

inline bool savePixmapToConfiguredPath(const QPixmap &pixmap, QString *savedPath, QString *errorText)
{
    if (pixmap.isNull()) {
        if (errorText) {
            *errorText = QStringLiteral("\u622a\u56fe\u6570\u636e\u4e3a\u7a7a\u3002");
        }
        return false;
    }

    QSettings settings = AppSettings::createSettings();
    const QString dirPath = AppSettings::normalizeSavePath(
        settings.value(AppSettings::kSavePath, AppSettings::defaultSavePath()).toString());

    QDir dir(dirPath);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        if (errorText) {
            *errorText = QStringLiteral("\u4fdd\u5b58\u76ee\u5f55\u4e0d\u5b58\u5728\u4e14\u65e0\u6cd5\u521b\u5efa\uff1a\n%1")
                             .arg(QDir::toNativeSeparators(dirPath));
        }
        return false;
    }

    const QString format = AppSettings::normalizeSaveFormat(
        settings.value(AppSettings::kSaveFormat, AppSettings::kDefaultSaveFormat).toString());
    const QString extension =
        (format == QStringLiteral("JPG")) ? QStringLiteral("jpg") : QStringLiteral("png");

    const QString timestamp =
        QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz"));
    const QString baseName = QStringLiteral("Silo_%1").arg(timestamp);

    QString filePath = dir.filePath(QStringLiteral("%1.%2").arg(baseName, extension));
    int suffix = 1;
    while (QFileInfo::exists(filePath)) {
        filePath =
            dir.filePath(QStringLiteral("%1_%2.%3").arg(baseName).arg(suffix++).arg(extension));
    }

    const QByteArray formatBytes = format.toLatin1();
    if (!pixmap.save(filePath, formatBytes.constData())) {
        if (errorText) {
            *errorText = QStringLiteral("\u5199\u5165\u6587\u4ef6\u5931\u8d25\uff1a\n%1")
                             .arg(QDir::toNativeSeparators(filePath));
        }
        return false;
    }

    if (savedPath) {
        *savedPath = filePath;
    }
    if (errorText) {
        errorText->clear();
    }
    return true;
}

} // namespace FileSaver
