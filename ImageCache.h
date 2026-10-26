#pragma once
#include <QCache>
#include <QImage>

// One GUI-thread LRU for rebuildable original/thumbnail caches, with a shared 128 MiB target.
inline QCache<QString, QImage> &imageCache()
{
    static QCache<QString, QImage> cache(128 * 1024);
    return cache;
}
inline void cacheImage(const QString &key, const QImage &image)
{
    if (!image.isNull() && image.sizeInBytes() <= 128ll * 1024 * 1024)
        imageCache().insert(key, new QImage(image), qMax(1, int((image.sizeInBytes() + 1023) / 1024)));
}
inline QString thumbnailKey(const QString &signature)
{
    // 320×140 logical preview at DPR 2. Original image DPR is deliberately not reused.
    return "thumb:" + signature + ":320x140@2";
}
