#include "ClipboardService.h"
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <QUuid>

static const QString marker = QStringLiteral("application/x-silo-write");

HistoryEntry ClipboardService::snapshot(const QMimeData *mime)
{
    HistoryEntry entry;
    if (!mime) return entry;
    entry.hasPlain = mime->hasText();
    if (entry.hasPlain) entry.plain = mime->text();
    if (mime->hasHtml()) entry.html = mime->html();
    if (mime->hasUrls()) entry.urls = mime->urls();
    if (mime->hasImage()) {
        entry.image = qvariant_cast<QImage>(mime->imageData());
        if (entry.image.isNull()) entry.image = qvariant_cast<QPixmap>(mime->imageData()).toImage();
    }
    if (!entry.image.isNull()) {
        entry.type = ContentType::Image;
        entry.imageSize = entry.image.size();
        entry.image.setDevicePixelRatio(1);
        entry.thumbnail = entry.image.scaled(640, 280, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    } else if (!entry.urls.isEmpty()) entry.type = ContentType::Files;
    else if (!entry.html.isEmpty()) entry.type = ContentType::Html;
    if (!entry.image.isNull() || !entry.urls.isEmpty() || !entry.plain.isEmpty() || !entry.html.isEmpty())
        entry.fingerprint = contentFingerprint(entry);
    return entry;
}

ClipboardService::ClipboardService(QObject *parent) : QObject(parent)
{
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        const auto *mime = QApplication::clipboard()->mimeData();
        auto entry = snapshot(mime);
        emit currentChanged(entry.fingerprint);
        // A token alone is insufficient: the payload must also match this write.
        if (mime && mime->data(marker) == internalToken && !internalToken.isEmpty()
            && entry.fingerprint == internalSignature) return;
        internalSignature.clear();
        internalToken.clear();
        if (!paused && !entry.fingerprint.isEmpty()) emit collected(entry);
    });
}

bool ClipboardService::copy(const HistoryEntry &entry, bool plainOnly)
{
    auto *mime = new QMimeData;
    if (plainOnly) mime->setText(entry.hasPlain ? entry.plain : entry.preview());
    else {
        if (entry.hasPlain) mime->setText(entry.plain);
        if (!entry.html.isEmpty()) mime->setHtml(entry.html);
        if (!entry.urls.isEmpty()) mime->setUrls(entry.urls);
        if (entry.type == ContentType::Image) {
            if (entry.image.isNull()) { delete mime; return false; }
            mime->setImageData(entry.image);
        }
    }
    internalSignature = snapshot(mime).fingerprint;
    internalToken = QUuid::createUuid().toByteArray();
    mime->setData(marker, internalToken);
    QApplication::clipboard()->setMimeData(mime);
    const auto actual = snapshot(QApplication::clipboard()->mimeData());
    return actual.fingerprint == internalSignature;
}
