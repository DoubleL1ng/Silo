#include "CaptureGeometry.h"
#include "ClipboardService.h"
#include "HistoryModel.h"
#include "HistoryRepository.h"
#include "AppSettings.h"
#include <QApplication>
#include <QBuffer>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QTemporaryDir>
#include <QUuid>
#include <QDebug>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

int runCoreChecks()
{
    QTemporaryDir temporary(QDir(QCoreApplication::applicationDirPath()).filePath("check-XXXXXX"));
    qputenv("SILO_DATA_DIR", temporary.path().toUtf8());
    QJsonArray results;
    int failures = 0;
    auto check = [&](const QString &name, bool ok) {
        results.append(QJsonObject{{"check", name}, {"passed", ok}});
        if (!ok) ++failures;
        qInfo().noquote() << (ok ? "PASS" : "FAIL") << name;
    };
    auto textEntry = [](const QString &text) {
        HistoryEntry e; e.id = QUuid::createUuid().toString(); e.hasPlain = true; e.plain = text;
        e.createdAt = e.lastCapturedAt = e.retentionBaseAt = 1234567890000;
        e.fingerprint = contentFingerprint(e); return e;
    };
    HistoryRepository repository(QDir(temporary.path()).filePath("roundtrip"));
    HistoryEntry text = textEntry(QStringLiteral("  \t缩进\r\n\r\n结尾  \r\n"));
    HistoryEntry html = textEntry(QStringLiteral("  侧影\r\n")); html.type = ContentType::Html; html.html = QStringLiteral("<b>侧影</b><p>格式</p>"); html.fingerprint = contentFingerprint(html);
    HistoryEntry files; files.id = "files"; files.type = ContentType::Files;
    files.urls = {QUrl::fromLocalFile("C:/示例/one.txt"), QUrl::fromLocalFile("D:/two space.txt")}; files.fingerprint = contentFingerprint(files);
    HistoryEntry session = textEntry("session"); session.persistent = false;
    const auto saved = repository.save({text, html, files, session}, 1, 0);
    const auto loaded = repository.load();
    check("original text including whitespace and CRLF", saved.error.isEmpty() && loaded.entries.size() == 3 && loaded.entries[0].plain == text.plain);
    check("plain plus HTML roundtrip", loaded.entries.size() == 3 && loaded.entries[1].plain == html.plain && loaded.entries[1].html == html.html);
    check("ordered file URLs roundtrip", loaded.entries.size() == 3 && loaded.entries[2].urls == files.urls);
    check("session payload never persisted", loaded.entries.size() == 3 && !QFile::exists(QDir(temporary.path()).filePath("roundtrip/images/session.png")));
    QMimeData mime; mime.setText(text.plain); mime.setHtml(html.html);
    const auto snapshot = ClipboardService::snapshot(&mime);
    check("clipboard captures both original representations", snapshot.plain == text.plain && snapshot.html == html.html);
    auto altered = text; altered.plain = altered.plain.trimmed();
    check("format differences have distinct fingerprints", contentFingerprint(altered) != contentFingerprint(text));
    HistoryModel model;
    LoadResult seed;
    for (int i = 0; i < 30; ++i) { auto e = textEntry(QString::number(i)); e.favorite = true; seed.entries << e; }
    model.setLoaded(seed);
    model.add(textEntry("ordinary"));
    check("30 favorites leave full ordinary quota available", model.count() == 31 && model.favoriteCount() == 30);
    QString id;
    for (const auto &entry : model.snapshot()) if (entry.plain == "ordinary") id = entry.id;
    model.use(id);
    check("copy keeps browsing order", model.snapshot().last().id == id);
    model.remove(id); model.undoRemove();
    check("single delete undo preserves ID and payload", model.find(id) && model.find(id)->plain == "ordinary");
    auto settings = AppSettings::createSettings(); settings.setValue("history/mode", "session"); settings.sync();
    model.add(textEntry("session-only"));
    bool foundSession = false, foundPersistent = false;
    for (const auto &entry : model.snapshot()) { foundSession |= !entry.persistent; foundPersistent |= entry.persistent; }
    check("record mode belongs to each entry", foundSession && foundPersistent);
    const auto legacyDir = QDir(temporary.path()).filePath("legacy"); QDir().mkpath(legacyDir);
    QJsonArray legacy{QJsonObject{{"type", "text"}, {"text", " legacy \r\n"}, {"ts", 1200000000000.0}, {"fav", true}},
        QJsonObject{{"type", "files"}, {"items", QJsonArray{"C:/one.txt", "D:/two.txt"}}, {"ts", 0}}};
    QFile legacyFile(QDir(legacyDir).filePath("index.json")); const bool legacyOpened = legacyFile.open(QIODevice::WriteOnly); Q_UNUSED(legacyOpened); legacyFile.write(QJsonDocument(legacy).toJson()); legacyFile.close();
    HistoryRepository legacyStore(legacyDir); const auto migrated = legacyStore.load();
    check("legacy time favorite order and file list", migrated.entries.size() == 2 && migrated.entries[0].favorite && migrated.entries[0].createdAt == 1200000000000 && migrated.entries[1].urls.size() == 2 && migrated.entries[1].createdAt == 0);
    check("legacy source backed up before migration", QFile::exists(QDir(legacyDir).filePath("index.legacy.json")));
    check("migration can commit new schema", legacyStore.save(migrated.entries, 1, 0).error.isEmpty() && !legacyStore.load().legacy);
    HistoryEntry image; image.id = "image"; image.type = ContentType::Image;
    image.image = QImage(1920, 1080, QImage::Format_ARGB32); image.image.fill(QColor(30, 120, 180, 128)); image.imageSize = image.image.size(); image.fingerprint = contentFingerprint(image);
    const auto firstImage = repository.save({text, image}, 2, 0);
    QElapsedTimer timer; timer.start();
    auto metadata = firstImage.entries; if (!metadata.isEmpty()) metadata.first().favorite = true;
    const auto metadataSave = repository.save(metadata, 3, 0);
    const auto metadataMs = timer.elapsed();
    check("image first encode then zero metadata re-encodes", firstImage.encodedImages == 1 && metadataSave.encodedImages == 0 && metadataSave.error.isEmpty());
    auto imageLoaded = repository.load();
    check("startup loads thumbnail without original", imageLoaded.entries.size() == 2 && imageLoaded.entries[1].image.isNull() && !imageLoaded.entries[1].thumbnail.isNull());
    const QString originalPath = imageLoaded.entries.size() == 2 ? repository.imagePath(imageLoaded.entries[1].imageFile) : QString();
    QImage decoded(originalPath);
    check("image pixels and transparency preserved", !decoded.isNull() && decoded == image.image);
    check("content path traversal rejected", repository.imagePath("../outside.png").isEmpty() && repository.imagePath("C:/outside.png").isEmpty());
#ifdef Q_OS_WIN
    const auto indexPath = QDir(temporary.path()).filePath("roundtrip/index.json");
    HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(indexPath.utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    const auto failedSave = repository.save({html}, 4, 0);
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    const auto afterFailure = repository.load();
    check("failed index commit leaves previous valid index", handle != INVALID_HANDLE_VALUE && !failedSave.error.isEmpty() && afterFailure.entries.size() == 2 && afterFailure.entries.first().id == text.id);
    const auto clearRoot = QDir(temporary.path()).filePath("clear-failure");
    HistoryRepository clearFailureStore(clearRoot);
    auto keepFavorite = text; keepFavorite.favorite = true;
    clearFailureStore.save({keepFavorite, html}, 1, 0);
    const auto backupPath = QDir(clearRoot).filePath("index.backup.json");
    HANDLE backupHandle = CreateFileW(reinterpret_cast<LPCWSTR>(backupPath.utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    const auto failedClear = clearFailureStore.save({keepFavorite}, 2, 1, {}, true);
    if (backupHandle != INVALID_HANDLE_VALUE) CloseHandle(backupHandle);
    const auto recoveredClear = clearFailureStore.load();
    check("failed clear backup preserves unselected favorites", backupHandle != INVALID_HANDLE_VALUE && !failedClear.error.isEmpty()
        && recoveredClear.entries.size() == 1 && recoveredClear.entries.first().favorite && recoveredClear.entries.first().id == text.id);
#endif
    const auto cleared = repository.save({}, 5, 1, {}, true);
    const auto stale = repository.save({text}, 4, 0);
    check("clear generation rejects old queued snapshot", cleared.error.isEmpty() && !stale.error.isEmpty() && repository.load().entries.isEmpty());
    // Destroy the new main index; its backup must also reflect the clear boundary.
    QFile damaged(QDir(temporary.path()).filePath("roundtrip/index.json")); const bool damageOpened = damaged.open(QIODevice::WriteOnly); Q_UNUSED(damageOpened); damaged.write("broken"); damaged.close();
    check("clear cannot resurrect through backup recovery", repository.load().entries.isEmpty());
    {
        HistoryPersistence queue;
        queue.save({text}, 1, 0);
        queue.save({}, 2, 1, {}, true);
        queue.save({text}, 1, 0);
        QElapsedTimer waiting; waiting.start();
        while (!queue.idle() && waiting.elapsed() < 2000) {
            QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec();
        }
        HistoryRepository queueStore;
        check("FIFO clear barrier survives late old-generation request", queue.idle() && queueStore.load().entries.isEmpty());
    }
    HistoryRepository quota(QDir(temporary.path()).filePath("quota"));
    auto oldPayload = textEntry(QString(4096, 'a')); oldPayload.id = "old";
    auto newPayload = textEntry(QString(8192, 'b')); newPayload.id = "new";
    quota.save({oldPayload}, 1, 0); quota.diskBudget = 20 * 1024;
    const auto quotaSaved = quota.save({oldPayload, newPayload}, 2, 0);
    check("quota reclaims ordinary content including backup references", quotaSaved.error.isEmpty() && quotaSaved.evictedIds.contains("old") && quota.load().entries.size() == 1);
    HistoryRepository favoriteQuota(QDir(temporary.path()).filePath("favorite-quota"));
    oldPayload.favorite = true; favoriteQuota.save({oldPayload}, 1, 0); favoriteQuota.diskBudget = 20 * 1024;
    const auto quotaFailed = favoriteQuota.save({oldPayload, newPayload}, 2, 0);
    check("quota failure preserves favorites and old valid index", !quotaFailed.error.isEmpty() && favoriteQuota.load().entries.size() == 1 && favoriteQuota.load().entries.first().favorite);
    check("normal crop mapping", capturePixelRect(QRectF(10, 20, 100, 50), QSize(1000, 500), QSize(1000, 500)) == QRect(10, 20, 100, 50));
    check("reverse drag normalized", capturePixelRect(QRectF(QPointF(110, 70), QPointF(10, 20)).normalized(), QSize(1000, 500), QSize(1000, 500)) == QRect(10, 20, 100, 50));
    const QRect global(-1910, -180, 100, 50); const QRect desktop(-1920, -200, 3840, 1280);
    check("negative desktop origin removed once", capturePixelRect(QRectF(global.translated(-desktop.topLeft())), desktop.size(), desktop.size()) == QRect(10, 20, 100, 50));
    check("fractional DPR outward rounding", capturePixelRect(QRectF(1, 1, 3, 3), QSize(100, 100), QSize(150, 150)) == QRect(1, 1, 5, 5));
    QJsonObject report{{"failures", failures}, {"checks", results}, {"metadataSaveMs", double(metadataMs)}, {"metadataEncodedImages", metadataSave.encodedImages},
        {"temporaryDirectoryValid", temporary.isValid()}, {"storageError", saved.error}, {"loadError", loaded.error}, {"legacyError", migrated.error}};
    const QString output = qEnvironmentVariable("SILO_CHECK_REPORT");
    if (!output.isEmpty()) { QFile file(output); if (file.open(QIODevice::WriteOnly)) file.write(QJsonDocument(report).toJson()); }
    return failures ? 1 : 0;
}
