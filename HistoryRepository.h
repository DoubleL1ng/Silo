#pragma once
#include "HistoryEntry.h"
#include <QHash>
#include <QObject>
#include <QThread>

struct LoadResult {
    HistoryEntries entries;
    QString error;
    bool writable = true;
    bool legacy = false;
    quint64 generation = 0;
};
struct SaveResult {
    HistoryEntries entries;
    QString error;
    QStringList evictedIds;
    quint64 revision = 0;
    quint64 generation = 0;
    int encodedImages = 0;
    QStringList attemptedIds;
};
Q_DECLARE_METATYPE(LoadResult)
Q_DECLARE_METATYPE(SaveResult)

// Synchronous storage core, exclusively used by one FIFO worker (or isolated checks).
class HistoryRepository {
public:
    explicit HistoryRepository(QString directory = {});
    static QString storageDir();
    QString imagePath(const QString &file) const;
    LoadResult load();
    SaveResult save(HistoryEntries entries, quint64 revision, quint64 generation,
                    const QStringList &protectedFiles = {}, bool clearBoundary = false);
    qint64 diskBudget = 512ll * 1024 * 1024;
private:
    QString root;
    QHash<QString, HistoryEntry> preparedImages;
    bool writeBlocked = false;
    quint64 minimumGeneration = 0;
};

class HistoryPersistence : public QObject {
    Q_OBJECT
public:
    explicit HistoryPersistence(QObject *parent = nullptr);
    ~HistoryPersistence();
    void load();
    void save(const HistoryEntries &entries, quint64 revision, quint64 generation,
              const QStringList &protectedFiles = {}, bool clearBoundary = false);
    void readImage(const QString &id, const QString &file, quint64 request);
    void readThumbnail(const QString &id, const QString &file);
    void separateCommands() { ++mergeEpoch; }
    bool idle() const { return pending == 0 && saves.isEmpty() && !saving; }
    bool savesIdle() const { return saves.isEmpty() && !saving; }
signals:
    void loaded(const LoadResult &result);
    void saved(const SaveResult &result);
    void imageReady(const QString &id, quint64 request, const QImage &image);
    void thumbnailReady(const QString &id, const QImage &image);
private:
    QThread thread;
    QObject *worker;
    HistoryRepository repository;
    int pending = 0;
    struct SaveRequest {
        HistoryEntries entries;
        quint64 revision = 0, generation = 0;
        QStringList protectedFiles;
        bool boundary = false;
        quint64 epoch = 0;
    };
    QList<SaveRequest> saves;
    bool saving = false;
    quint64 mergeEpoch = 0;
    void startNextSave();
};
