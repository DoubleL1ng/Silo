#pragma once
#include "HistoryEntry.h"
#include "HistoryRepository.h"
#include <QAbstractListModel>
#include <QTimer>
#include <QSet>

class HistoryModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles { EntryRole = Qt::UserRole + 1, HeaderRole, CurrentRole };
    explicit HistoryModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    HistoryEntry *find(const QString &id);
    const HistoryEntry *find(const QString &id) const;
    QString idAt(const QModelIndex &index) const;
    QModelIndex indexForId(const QString &id) const;
    bool add(HistoryEntry entry);
    void use(const QString &id);
    void favorite(const QString &id);
    void remove(const QString &id);
    void undoRemove();
    void clearIds(const QStringList &ids);
    void filter(const QString &query, int type, bool favorites);
    void reorder();
    void reorderIfNeeded() { if (reorderPending) reorder(); }
    void setCurrent(const QString &signature);
    void setLoaded(const LoadResult &result);
    void saved(const SaveResult &result);
    void enforceLimits();
    void applyPolicy();
    void setFavoritesCollapsed(bool collapsed);
    bool favoritesCollapsed = false;
    int count() const { return entries.size(); }
    int matches() const;
    int favoriteCount() const;
    bool hasUndo() const { return !removed.id.isEmpty(); }
    HistoryEntries snapshot() const { return entries; }
    QStringList protectedFiles() const;
    qint64 transientBytes() const;
    int unsavedCount() const;
    bool hasPendingChanges() const { return revision > committedRevision; }
    bool savingSlowly() const;
    int nextPendingNoticeMs() const;
    void refreshPendingRows();
    bool promote(const QString &id);
    void thumbnailReady(const QString &id, const QImage &image);
    quint64 revision = 0;
    quint64 committedRevision = 0;
    quint64 failedRevision = 0;
    quint64 generation = 0;
    bool ready = false;
    bool writable = true;
    QString error;
signals:
    void changed(bool clearBoundary = false);
    void feedback(const QString &text);
    void undoChanged(bool available);
    void thumbnailRequested(const QString &id, const QString &file);
    void structureAboutToChange();
    void structureChanged();
    void stateChanged();
private:
    struct Row { QString id; QString header; QString key; };
    QList<Row> rows;
    HistoryEntries entries;
    HistoryEntry removed;
    int removedPosition = -1;
    QTimer undoTimer;
    QString query;
    int typeFilter = 0;
    bool onlyFavorites = false;
    QString current;
    bool reorderPending = false;
    QHash<QString, QString> promotions;
    mutable QSet<QString> pendingThumbnails;
    void rebuild();
    void notifyEntry(const QString &id, const QList<int> &roles = {EntryRole});
    void touch(bool clearBoundary = false);
};
