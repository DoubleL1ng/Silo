#pragma once

#include "HistoryItemDelegate.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPixmap>
#include <QStandardPaths>
#include <QStringList>
#include <QVariant>

// 剪贴板历史落盘：AppData/history/index.json + images/<sha256>.png。
// 图片按内容哈希存储，天然去重；保存时顺带清理未被索引引用的图片。
namespace HistoryStore {

struct Entry {
    int type = HistoryItemDelegate::TypeText;
    QVariant data;
    qint64 timestamp = 0;
    bool favorite = false;
};

inline QString storageDir()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
        .filePath(QStringLiteral("history"));
}

inline QString imagesDir()
{
    return QDir(storageDir()).filePath(QStringLiteral("images"));
}

inline QString indexFilePath()
{
    return QDir(storageDir()).filePath(QStringLiteral("index.json"));
}

inline bool save(const QList<Entry> &entries)
{
    if (!QDir().mkpath(imagesDir())) {
        return false;
    }

    QJsonArray array;
    QStringList keptImageFiles;

    for (const Entry &entry : entries) {
        QJsonObject obj;
        obj.insert(QStringLiteral("ts"), entry.timestamp);
        obj.insert(QStringLiteral("fav"), entry.favorite);

        switch (entry.type) {
        case HistoryItemDelegate::TypeImage: {
            const QPixmap pixmap = entry.data.value<QPixmap>();
            if (pixmap.isNull()) {
                continue;
            }
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            if (!pixmap.save(&buffer, "PNG")) {
                continue;
            }
            const QString fileName = QString::fromLatin1(
                                         QCryptographicHash::hash(bytes, QCryptographicHash::Sha256)
                                             .toHex())
                                     + QStringLiteral(".png");
            const QString filePath = QDir(imagesDir()).filePath(fileName);
            if (!QFileInfo::exists(filePath)) {
                QFile file(filePath);
                if (!file.open(QIODevice::WriteOnly)) {
                    continue;
                }
                file.write(bytes);
            }
            keptImageFiles.append(fileName);
            obj.insert(QStringLiteral("type"), QStringLiteral("image"));
            obj.insert(QStringLiteral("file"), fileName);
            break;
        }
        case HistoryItemDelegate::TypeFiles:
            obj.insert(QStringLiteral("type"), QStringLiteral("files"));
            obj.insert(QStringLiteral("items"), QJsonArray::fromStringList(entry.data.toStringList()));
            break;
        case HistoryItemDelegate::TypeHtml:
            obj.insert(QStringLiteral("type"), QStringLiteral("html"));
            obj.insert(QStringLiteral("text"), entry.data.toString());
            break;
        case HistoryItemDelegate::TypeText:
        default:
            obj.insert(QStringLiteral("type"), QStringLiteral("text"));
            obj.insert(QStringLiteral("text"), entry.data.toString());
            break;
        }

        array.append(obj);
    }

    QFile file(indexFilePath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    file.write(QJsonDocument(array).toJson(QJsonDocument::Compact));
    file.close();

    const QFileInfoList existing = QDir(imagesDir()).entryInfoList(QDir::Files);
    for (const QFileInfo &info : existing) {
        if (!keptImageFiles.contains(info.fileName())) {
            QFile::remove(info.absoluteFilePath());
        }
    }

    return true;
}

inline QList<Entry> load()
{
    QList<Entry> entries;

    QFile file(indexFilePath());
    if (!file.open(QIODevice::ReadOnly)) {
        return entries;
    }
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!document.isArray()) {
        return entries;
    }

    const QJsonArray array = document.array();
    for (const QJsonValue &value : array) {
        const QJsonObject obj = value.toObject();
        const QString type = obj.value(QStringLiteral("type")).toString();
        Entry entry;
        entry.timestamp = static_cast<qint64>(obj.value(QStringLiteral("ts")).toDouble());
        entry.favorite = obj.value(QStringLiteral("fav")).toBool();

        if (type == QStringLiteral("image")) {
            const QString filePath = QDir(imagesDir())
                                         .filePath(obj.value(QStringLiteral("file")).toString());
            QPixmap pixmap;
            if (!pixmap.load(filePath)) {
                continue;
            }
            entry.type = HistoryItemDelegate::TypeImage;
            entry.data = pixmap;
        } else if (type == QStringLiteral("files")) {
            entry.type = HistoryItemDelegate::TypeFiles;
            entry.data = obj.value(QStringLiteral("items")).toArray().toVariantList();
        } else if (type == QStringLiteral("html")) {
            entry.type = HistoryItemDelegate::TypeHtml;
            entry.data = obj.value(QStringLiteral("text")).toString();
        } else {
            const QString text = obj.value(QStringLiteral("text")).toString();
            if (text.isEmpty()) {
                continue;
            }
            entry.type = HistoryItemDelegate::TypeText;
            entry.data = text;
        }

        entries.append(entry);
    }

    return entries;
}

inline void clearStore()
{
    QDir(storageDir()).removeRecursively();
}

} // namespace HistoryStore
