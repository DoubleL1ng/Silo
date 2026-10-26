#pragma once
#include "HistoryEntry.h"
#include <QObject>

class QMimeData;
class ClipboardService : public QObject {
    Q_OBJECT
public:
    explicit ClipboardService(QObject *parent = nullptr);
    static HistoryEntry snapshot(const QMimeData *mime);
    bool copy(const HistoryEntry &entry, bool plainOnly = false);
    bool paused = false;
signals:
    void collected(const HistoryEntry &entry);
    void currentChanged(const QString &fingerprint);
private:
    QString internalSignature;
    QByteArray internalToken;
};
