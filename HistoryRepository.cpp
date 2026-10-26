#include "HistoryRepository.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>

namespace {
bool atomicWrite(const QString &path, const QByteArray &bytes, QString &error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        error = QStringLiteral("无法写入历史文件：%1").arg(file.errorString());
        return false;
    }
    return true;
}

bool validDocument(const QByteArray &bytes, QJsonDocument &document)
{
    QJsonParseError error;
    document = QJsonDocument::fromJson(bytes, &error);
    return error.error == QJsonParseError::NoError && (document.isArray()
        || (document.isObject() && document.object().value("entries").isArray()
            && document.object().value("schemaVersion").isDouble()));
}

QByteArray readBytes(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QSet<QString> imageReferences(const QJsonDocument &document)
{
    QSet<QString> files;
    const auto array = document.isArray() ? document.array() : document.object()["entries"].toArray();
    for (const auto &value : array) {
        const auto obj = value.toObject();
        if (!obj["file"].toString().isEmpty()) files.insert(obj["file"].toString());
    }
    return files;
}

QJsonObject serialize(const HistoryEntry &entry)
{
    QJsonObject obj;
    obj["id"] = entry.id;
    obj["type"] = int(entry.type);
    obj["hasPlain"] = entry.hasPlain;
    obj["plain"] = entry.plain;
    obj["html"] = entry.html;
    QJsonArray urls;
    for (const auto &url : entry.urls) urls.append(QString::fromLatin1(url.toEncoded()));
    obj["urls"] = urls;
    obj["file"] = entry.imageFile;
    obj["fingerprint"] = entry.fingerprint;
    obj["width"] = entry.imageSize.width();
    obj["height"] = entry.imageSize.height();
    obj["bytes"] = double(entry.imageBytes);
    obj["createdAt"] = double(entry.createdAt);
    obj["capturedAt"] = double(entry.lastCapturedAt);
    obj["usedAt"] = double(entry.lastUsedAt);
    obj["retentionAt"] = double(entry.retentionBaseAt);
    obj["favorite"] = entry.favorite;
    obj["favoriteOrder"] = double(entry.favoriteOrder);
    return obj;
}
}

HistoryRepository::HistoryRepository(QString directory)
    : root(directory.isEmpty() ? storageDir() : std::move(directory)) {}

QString HistoryRepository::storageDir()
{
    const QString overridePath = qEnvironmentVariable("SILO_DATA_DIR");
    return QDir(overridePath.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) : overridePath).filePath("history");
}

QString HistoryRepository::imagePath(const QString &file) const
{
    // Only content-addressed basenames are permitted, including legacy image references.
    static const QRegularExpression name(QStringLiteral("^[a-fA-F0-9]{64}\\.png$"));
    if (!name.match(file).hasMatch()) return {};
    const QString path = QDir(root).filePath("images/" + file);
    if (QFileInfo(path).isSymLink() || QFileInfo(QDir(root).filePath("images")).isSymLink()) return {};
    return path;
}

LoadResult HistoryRepository::load()
{
    writeBlocked = false;
    LoadResult result;
    minimumGeneration = readBytes(QDir(root).filePath("clear-generation")).trimmed().toULongLong();
    const QString mainPath = QDir(root).filePath("index.json");
    const QString backupPath = QDir(root).filePath("index.backup.json");
    if (!QFileInfo::exists(mainPath) && !QFileInfo::exists(backupPath) && minimumGeneration == 0) return result;
    QJsonDocument document;
    QByteArray bytes = readBytes(mainPath);
    bool valid = validDocument(bytes, document);
    if (valid && document.isObject() && document.object()["schemaVersion"].toInt() > 1) {
        result.error = QStringLiteral("这些记录由较新版本的侧影保存，请更新侧影后打开。");
        result.writable = false;
        writeBlocked = true;
        return result;
    }
    auto generationOf = [](const QJsonDocument &doc) {
        return quint64(doc.object()["generation"].toDouble());
    };
    if (valid && generationOf(document) < minimumGeneration) valid = false;
    if (!valid) {
        QJsonDocument backup;
        bool stagedRecovery = false;
        auto backupBytes = readBytes(backupPath);
        bool backupValid = validDocument(backupBytes, backup) && generationOf(backup) >= minimumGeneration
            && backup.object()["schemaVersion"].toInt() <= 1;
        if (!backupValid && minimumGeneration > 0) {
            backupBytes = readBytes(QDir(root).filePath("index.clear.json"));
            backupValid = validDocument(backupBytes, backup) && generationOf(backup) >= minimumGeneration
                && backup.object()["schemaVersion"].toInt() == 1;
            stagedRecovery = backupValid;
        }
        if (backupValid) {
            if (!bytes.isEmpty()) {
                QString ignored;
                atomicWrite(QDir(root).filePath("index.damaged.json"), bytes, ignored);
            }
            document = backup;
            bytes = backupBytes;
            QString repairError;
            if (!atomicWrite(mainPath, bytes, repairError)) {
                result.writable = false;
                writeBlocked = true;
            }
            result.error = (stagedRecovery ? QStringLiteral("已恢复上次清空的结果，未选中的收藏已保留。")
                : QStringLiteral("已恢复上次保存的记录，最近的修改可能未保留。")) + repairError;
        } else if (minimumGeneration > 0) {
            // A durable clear boundary must never resurrect an older index or backup.
            result.generation = minimumGeneration;
            result.error = QStringLiteral("上次清空未能保存，请重试。原来的记录不会重新出现。");
            return result;
        } else {
            result.error = QStringLiteral("暂时无法读取历史记录，原文件没有改动。请重试或查看保存位置。");
            result.writable = false;
            writeBlocked = true;
            return result;
        }
    }
    result.legacy = document.isArray();
    result.generation = qMax(minimumGeneration, generationOf(document));
    if (result.legacy && !QFileInfo::exists(QDir(root).filePath("index.legacy.json"))) {
        if (!atomicWrite(QDir(root).filePath("index.legacy.json"), bytes, result.error)) {
            result.writable = false;
            writeBlocked = true;
        }
    }
    const auto array = result.legacy ? document.array() : document.object()["entries"].toArray();
    qint64 order = 0;
    int thumbnailCount = 0;
    for (const auto &value : array) {
        const auto obj = value.toObject();
        HistoryEntry entry;
        entry.id = obj["id"].toString(QUuid::createUuid().toString(QUuid::WithoutBraces));
        if (result.legacy) {
            const QString type = obj["type"].toString();
            if (type == "image") entry.type = ContentType::Image;
            else if (type == "files") entry.type = ContentType::Files;
            else if (type == "html") entry.type = ContentType::Html;
            else if (type != "text") {
                result.error = QStringLiteral("部分旧记录无法识别，已保留原文件。请更新侧影后重试。");
                result.writable = false;
                writeBlocked = true;
                continue;
            }
            entry.createdAt = qint64(obj["ts"].toDouble());
            entry.lastCapturedAt = entry.retentionBaseAt = entry.createdAt;
            entry.favorite = obj["fav"].toBool();
            entry.favoriteOrder = ++order;
            if (entry.type == ContentType::Html) entry.html = obj["text"].toString();
            if (entry.type == ContentType::Text) { entry.hasPlain = true; entry.plain = obj["text"].toString(); }
            for (const auto &path : obj["items"].toArray()) entry.urls << QUrl::fromLocalFile(path.toString());
        } else {
            const int type = obj["type"].toInt(-1);
            if (type < 0 || type > 3) {
                result.error = QStringLiteral("历史包含无法识别的类型，已停止写入。");
                result.writable = false;
                writeBlocked = true;
                continue;
            }
            entry.type = ContentType(type);
            entry.hasPlain = obj["hasPlain"].toBool();
            entry.plain = obj["plain"].toString();
            entry.html = obj["html"].toString();
            for (const auto &url : obj["urls"].toArray()) entry.urls << QUrl::fromEncoded(url.toString().toLatin1());
            entry.createdAt = qint64(obj["createdAt"].toDouble());
            entry.lastCapturedAt = qint64(obj["capturedAt"].toDouble());
            entry.lastUsedAt = qint64(obj["usedAt"].toDouble());
            entry.retentionBaseAt = qint64(obj["retentionAt"].toDouble());
            entry.favorite = obj["favorite"].toBool();
            entry.favoriteOrder = qint64(obj["favoriteOrder"].toDouble());
            entry.fingerprint = obj["fingerprint"].toString();
            entry.imageSize = QSize(obj["width"].toInt(), obj["height"].toInt());
            entry.imageBytes = qint64(obj["bytes"].toDouble());
        }
        entry.imageFile = obj["file"].toString();
        entry.state = SaveState::Saved;
        if (entry.type == ContentType::Image) {
            const auto path = imagePath(entry.imageFile);
            QImageReader reader(path);
            const auto size = reader.size();
            if (!path.isEmpty() && size.isValid()) {
                entry.imageSize = size;
                entry.imageBytes = QFileInfo(path).size();
                if (thumbnailCount++ < 32) {
                    reader.setScaledSize(size.scaled(640, 280, Qt::KeepAspectRatio));
                    entry.thumbnail = reader.read();
                }
            }
            if (path.isEmpty() || !size.isValid()) entry.error = QStringLiteral("原图无法读取 · 可重试");
            if (result.legacy && entry.fingerprint.isEmpty() && !path.isEmpty()) {
                // A one-time legacy fingerprint reads one image at a time and retains no original.
                auto original = entry;
                original.image = QImage(path);
                if (!original.image.isNull()) entry.fingerprint = contentFingerprint(original);
            }
        }
        const qint64 latestTrusted = QDateTime::currentMSecsSinceEpoch() + 86400000;
        for (qint64 *time : {&entry.createdAt, &entry.lastCapturedAt, &entry.lastUsedAt, &entry.retentionBaseAt})
            if (*time < 0 || *time > latestTrusted) *time = 0;
        if (entry.fingerprint.isEmpty()) entry.fingerprint = contentFingerprint(entry);
        result.entries << entry;
    }
    return result;
}

SaveResult HistoryRepository::save(HistoryEntries entries, quint64 revision, quint64 generation,
                                  const QStringList &protectedFiles, bool clearBoundary)
{
    SaveResult result;
    result.revision = revision;
    result.generation = generation;
    for (const auto &entry : entries) if (entry.persistent) result.attemptedIds << entry.id;
    if (writeBlocked || generation < minimumGeneration) {
        result.error = QStringLiteral("暂时无法保存，请先重新加载历史记录。");
        return result;
    }
    if (!QDir().mkpath(QDir(root).filePath("images"))) {
        result.error = QStringLiteral("无法创建历史目录。"); return result;
    }
    const bool boundary = clearBoundary || generation > minimumGeneration;
    entries.erase(std::remove_if(entries.begin(), entries.end(), [](const auto &e) { return !e.persistent; }), entries.end());
    const QString indexPath = QDir(root).filePath("index.json");
    const QString backupPath = QDir(root).filePath("index.backup.json");
    QJsonDocument oldDocument;
    const auto oldBytes = readBytes(indexPath);
    const bool oldValid = validDocument(oldBytes, oldDocument);
    QSet<QString> existingIds;
    const auto oldEntries = oldDocument.isArray() ? oldDocument.array() : oldDocument.object()["entries"].toArray();
    for (const auto &value : oldEntries) existingIds.insert(value.toObject()["id"].toString());
    bool newPayload = false;
    for (const auto &entry : entries) if (!existingIds.contains(entry.id)) newPayload = true;
    if (oldDocument.isArray()) newPayload = false; // Migration alone must not trim an oversized legacy store.
    bool compact = boundary || quint64(oldDocument.object()["generation"].toDouble()) < minimumGeneration;
    QJsonDocument legacyDocument;
    const auto legacyBytes = readBytes(QDir(root).filePath("index.legacy.json"));
    const bool hasLegacy = validDocument(legacyBytes, legacyDocument);
    QHash<QString, QByteArray> newFiles;
    for (auto &entry : entries) {
        if (entry.type != ContentType::Image) continue;
        if (entry.imageFile.isEmpty()) {
            const auto prepared = preparedImages.constFind(entry.fingerprint);
            if (prepared != preparedImages.cend()) {
                entry.imageFile = prepared->imageFile;
                entry.imageBytes = prepared->imageBytes;
            } else {
                QByteArray bytes;
                QBuffer buffer(&bytes);
                buffer.open(QIODevice::WriteOnly);
                if (entry.image.isNull() || !entry.image.save(&buffer, "PNG")) {
                    result.error = QStringLiteral("这张图片暂时无法保存，请重试。"); return result;
                }
                ++result.encodedImages;
                entry.imageFile = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()) + ".png";
                entry.imageBytes = bytes.size();
                newFiles.insert(entry.imageFile, bytes);
            }
        }
        if (imagePath(entry.imageFile).isEmpty()) { result.error = QStringLiteral("历史图片路径无效，已拒绝写入。"); return result; }
    }
    auto makeDocument = [&] {
        QJsonArray array;
        for (const auto &entry : entries) array.append(serialize(entry));
        return QJsonDocument(QJsonObject{{"schemaVersion", 1}, {"revision", double(revision)},
            {"generation", double(generation)}, {"entries", array}});
    };
    auto usage = [&] {
        const auto currentBytes = makeDocument().toJson(QJsonDocument::Compact).size();
        // Reserve enough index space for the next metadata-only backup as well.
        qint64 bytes = currentBytes + (compact || !oldValid ? currentBytes : qMax<qint64>(currentBytes, oldBytes.size()));
        if (hasLegacy && !compact) bytes += legacyBytes.size();
        QSet<QString> files;
        for (const auto &entry : entries) {
            if (!entry.imageFile.isEmpty() && !files.contains(entry.imageFile)) {
                files.insert(entry.imageFile);
                bytes += entry.imageBytes;
            }
        }
        for (const auto &file : protectedFiles)
            if (!files.contains(file)) { files.insert(file); bytes += QFileInfo(imagePath(file)).size(); }
        QSet<QString> backupFiles;
        if (!compact && oldValid) backupFiles.unite(imageReferences(oldDocument));
        if (!compact && hasLegacy) backupFiles.unite(imageReferences(legacyDocument));
        for (const auto &file : backupFiles)
            if (!files.contains(file)) { files.insert(file); bytes += QFileInfo(imagePath(file)).size(); }
        return bytes;
    };
    // Existing oversized installations are preserved until a write adds new payload.
    if (newPayload) {
        while (usage() > diskBudget) {
            // First release backup-only references through a verified compact commit.
            if (!compact) { compact = true; continue; }
            auto oldest = entries.end();
            for (auto it = entries.begin(); it != entries.end(); ++it)
                if (!it->favorite && existingIds.contains(it->id)
                    && (oldest == entries.end() || it->activity() < oldest->activity())) oldest = it;
            if (oldest == entries.end()) {
                result.error = QStringLiteral("保存空间不足，新内容尚未保存。已有收藏不受影响。"); return result;
            }
            result.evictedIds << oldest->id;
            entries.erase(oldest);
        }
    }
    for (auto it = newFiles.cbegin(); it != newFiles.cend(); ++it)
        if (!QFileInfo::exists(imagePath(it.key())) && !atomicWrite(imagePath(it.key()), it.value(), result.error)) return result;
    for (const auto &entry : entries) {
        if (!entry.imageFile.isEmpty()) {
            auto metadata = entry;
            metadata.image = {};
            metadata.thumbnail = {};
            preparedImages.insert(entry.fingerprint, metadata);
        }
    }
    const auto bytes = makeDocument().toJson(QJsonDocument::Compact);
    if (boundary) {
        // Stage the retained records before recording a clear boundary. A failed backup
        // commit must never lose favorites that were outside the selected clear scope.
        if (!atomicWrite(QDir(root).filePath("index.clear.json"), bytes, result.error)) return result;
        if (!atomicWrite(QDir(root).filePath("clear-generation"), QByteArray::number(generation), result.error)) return result;
        minimumGeneration = generation;
    }
    // Clear and quota boundaries also replace the backup so deleted content cannot return.
    const auto backupBytes = compact || !oldValid ? bytes : oldBytes;
    if (!atomicWrite(backupPath, backupBytes, result.error)) return result;
    if (!atomicWrite(indexPath, bytes, result.error)) return result;
    QFile::remove(QDir(root).filePath("index.clear.json"));
    QSet<QString> keep = imageReferences(makeDocument());
    QJsonDocument backup;
    if (validDocument(backupBytes, backup)) keep.unite(imageReferences(backup));
    keep.unite(QSet<QString>(protectedFiles.cbegin(), protectedFiles.cend()));
    // The legacy backup is retained for migration recovery until an explicit clear boundary.
    QJsonDocument legacy;
    if (!compact && validDocument(readBytes(QDir(root).filePath("index.legacy.json")), legacy))
        keep.unite(imageReferences(legacy));
    if (compact) QFile::remove(QDir(root).filePath("index.legacy.json"));
    for (const auto &file : QDir(QDir(root).filePath("images")).entryList({"*.png"}, QDir::Files))
        if (!keep.contains(file) && !imagePath(file).isEmpty()) QFile::remove(imagePath(file));
    for (auto it = preparedImages.begin(); it != preparedImages.end();)
        if (!keep.contains(it->imageFile)) it = preparedImages.erase(it); else ++it;
    result.entries = entries;
    return result;
}

HistoryPersistence::HistoryPersistence(QObject *parent) : QObject(parent), worker(new QObject)
{
    qRegisterMetaType<LoadResult>();
    qRegisterMetaType<SaveResult>();
    worker->moveToThread(&thread);
    connect(&thread, &QThread::finished, worker, &QObject::deleteLater);
    thread.start();
}
HistoryPersistence::~HistoryPersistence() { thread.quit(); thread.wait(); }
void HistoryPersistence::load()
{
    ++pending;
    QMetaObject::invokeMethod(worker, [this] {
        const auto result = repository.load();
        QMetaObject::invokeMethod(this, [this, result] { --pending; emit loaded(result); });
    });
}
void HistoryPersistence::save(const HistoryEntries &entries, quint64 revision, quint64 generation,
                              const QStringList &protectedFiles, bool clearBoundary)
{
    SaveRequest request{entries, revision, generation, protectedFiles, clearBoundary, mergeEpoch};
    if (!saves.isEmpty() && !saves.last().boundary && !clearBoundary && saves.last().generation == generation && saves.last().epoch == mergeEpoch) {
        saves.last() = request;
    } else saves.append(request);
    startNextSave();
}
void HistoryPersistence::startNextSave()
{
    if (saving || saves.isEmpty()) return;
    const auto request = saves.takeFirst();
    saving = true;
    ++pending;
    QMetaObject::invokeMethod(worker, [this, request] {
        const auto result = repository.save(request.entries, request.revision, request.generation, request.protectedFiles, request.boundary);
        QMetaObject::invokeMethod(this, [this, result] {
            --pending; saving = false;
            emit saved(result);
            startNextSave();
        });
    });
}
void HistoryPersistence::readImage(const QString &id, const QString &file, quint64 request)
{
    ++pending;
    QMetaObject::invokeMethod(worker, [this, id, file, request] {
        const auto path = repository.imagePath(file);
        const QImage image(path);
        QMetaObject::invokeMethod(this, [this, id, request, image] { --pending; emit imageReady(id, request, image); });
    });
}

void HistoryPersistence::readThumbnail(const QString &id, const QString &file)
{
    ++pending;
    QMetaObject::invokeMethod(worker, [this, id, file] {
        QImage image;
        const auto path = repository.imagePath(file);
        if (!path.isEmpty()) {
            QImageReader reader(path);
            if (reader.size().isValid()) {
                reader.setScaledSize(reader.size().scaled(640, 280, Qt::KeepAspectRatio));
                image = reader.read();
            }
        }
        QMetaObject::invokeMethod(this, [this, id, image] { --pending; emit thumbnailReady(id, image); });
    });
}
