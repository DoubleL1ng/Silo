#include "HistoryEntry.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QFileInfo>
#include <QTextDocument>

QString HistoryEntry::preview() const
{
    if (!fingerprint.isEmpty() && derivedFingerprint == fingerprint) return derivedPreview;
    QString preview;
    if (type == ContentType::Files) {
        QStringList paths;
        for (const auto &url : urls) paths << (url.isLocalFile() ? url.toLocalFile() : url.toString());
        preview = paths.join('\n');
    } else if (!html.isEmpty()) {
        // QTextDocument only parses here; it has no browser or remote resource loader.
        QTextDocument document;
        document.setHtml(html);
        preview = document.toPlainText();
    } else preview = plain;
    derivedFingerprint = fingerprint;
    derivedPreview = preview;
    return preview;
}

QString HistoryEntry::searchText() const
{
    return preview() + (type == ContentType::Image
        ? QStringLiteral(" %1×%2").arg(imageSize.width()).arg(imageSize.height()) : QString());
}

qint64 HistoryEntry::memoryBytes() const
{
    qint64 size = (plain.size() + html.size()) * 2 + image.sizeInBytes();
    for (const auto &url : urls) size += url.toEncoded().size();
    return size;
}

QString contentFingerprint(const HistoryEntry &entry)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << qint32(entry.type) << entry.hasPlain << entry.plain << entry.html << entry.urls;
    if (!entry.image.isNull()) {
        const QImage image = entry.image.convertToFormat(QImage::Format_RGBA8888);
        stream << image.size();
        QCryptographicHash pixels(QCryptographicHash::Sha256);
        for (int y = 0; y < image.height(); ++y)
            pixels.addData(QByteArrayView(reinterpret_cast<const char *>(image.constScanLine(y)), image.width() * 4));
        stream << pixels.result();
    } else if (entry.type == ContentType::Image) {
        stream << entry.imageFile;
    }
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
