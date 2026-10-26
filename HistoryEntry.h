#pragma once

#include <QDateTime>
#include <QImage>
#include <QList>
#include <QMetaType>
#include <QSize>
#include <QString>
#include <QUrl>

enum class ContentType { Text, Image, Files, Html };
enum class SaveState { Pending, Saved, Failed, Session };

// Original representations are independent; preview text is never a clipboard payload.
struct HistoryEntry {
    QString id;
    ContentType type = ContentType::Text;
    bool hasPlain = false;
    QString plain;
    QString html;
    QList<QUrl> urls;
    QImage image;
    QImage thumbnail;
    QString imageFile;
    QString fingerprint;
    QSize imageSize;
    qint64 imageBytes = 0;
    qint64 createdAt = 0;
    qint64 lastCapturedAt = 0;
    qint64 lastUsedAt = 0;
    qint64 retentionBaseAt = 0;
    qint64 favoriteOrder = 0;
    bool favorite = false;
    bool persistent = true;
    SaveState state = SaveState::Pending;
    // Runtime facts, deliberately independent of metadata dirtiness and the disk schema.
    bool contentCommitted = false;
    quint64 contentRevision = 0;
    quint64 metadataRevision = 0;
    quint64 committedRevision = 0;
    qint64 pendingSinceMs = 0;
    QString error;
    mutable QString derivedFingerprint;
    mutable QString derivedPreview;

    qint64 activity() const { return qMax(lastCapturedAt, lastUsedAt); }
    QString preview() const;
    QString searchText() const;
    qint64 memoryBytes() const;
};

using HistoryEntries = QList<HistoryEntry>;
Q_DECLARE_METATYPE(HistoryEntry)
Q_DECLARE_METATYPE(HistoryEntries)

QString contentFingerprint(const HistoryEntry &entry);
