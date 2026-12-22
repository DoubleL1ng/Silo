#include "LauncherShell.h"

#include <QCache>
#include <QCollator>
#include <QDir>
#include <QElapsedTimer>
#include <QHash>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMutex>
#include <QMutexLocker>
#include <QQueue>
#include <QSet>
#include <QThread>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <atomic>
#include <utility>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#endif

namespace {
QString normalizedPath(const QString &path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

QString pathKey(const QString &path)
{
    return normalizedPath(path).toCaseFolded();
}

struct CatalogResult {
    QList<LauncherEntry> entries;
    QString error;
};

struct IconRequest {
    QString path, identity, key;
    quint64 revision = 0;
    int size = 32;
    qreal dpr = 1;
};

struct CachedIcon {
    QImage image;
    qint64 retryAfter = 0;
};

struct LaunchRequest {
    QString id, path;
};

struct ShellQueue {
    QMutex mutex;
    QQueue<IconRequest> icons;
    QQueue<LaunchRequest> launches;
    QSet<QString> pendingIcons, pendingLaunches;
    QHash<QString, quint64> iconRevisions;
    bool scheduled = false;
    std::atomic_bool stopping{false};
    std::atomic_bool shellReady{false};
};

CatalogResult scanPrograms(const std::shared_ptr<ShellQueue> &queue)
{
    CatalogResult result;
#ifdef Q_OS_WIN
    QStringList folders;
    int unavailable = 0;
    const KNOWNFOLDERID *ids[] = {&FOLDERID_Programs, &FOLDERID_CommonPrograms};
    for (const auto *id : ids) {
        PWSTR folder = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_DONT_VERIFY, nullptr, &folder)) && folder) {
            folders.append(normalizedPath(QString::fromWCharArray(folder)));
        } else {
            ++unavailable;
        }
        CoTaskMemFree(folder);
    }
    QSet<QString> seenFolders, seenEntries;
    while (!folders.isEmpty() && !queue->stopping.load()) {
        const QString directory = folders.takeLast();
        const QString directoryKey = pathKey(directory);
        if (seenFolders.contains(directoryKey)) continue;
        seenFolders.insert(directoryKey);
        const std::wstring nativeDirectory = QDir::toNativeSeparators(directory).toStdWString();
        const DWORD attributes = GetFileAttributesW(nativeDirectory.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            if (GetLastError() == ERROR_ACCESS_DENIED) ++unavailable;
            continue;
        }
        // Junctions and directory links can lead outside Programs or form loops.
        if (!(attributes & FILE_ATTRIBUTE_DIRECTORY) || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        const std::wstring pattern = nativeDirectory + L"\\*";
        WIN32_FIND_DATAW item{};
        HANDLE handle = FindFirstFileW(pattern.c_str(), &item);
        if (handle == INVALID_HANDLE_VALUE) {
            if (GetLastError() != ERROR_FILE_NOT_FOUND) ++unavailable;
            continue;
        }
        do {
            if (queue->stopping.load()) break;
            const QString name = QString::fromWCharArray(item.cFileName);
            if (name == QLatin1String(".") || name == QLatin1String("..")) continue;
            const QString path = QDir(directory).filePath(name);
            if (item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!(item.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) folders.append(path);
            } else if (name.endsWith(QLatin1String(".lnk"), Qt::CaseInsensitive)) {
                const QString key = pathKey(path);
                if (seenEntries.contains(key)) continue;
                seenEntries.insert(key);
                LauncherEntry entry;
                entry.name = name.left(name.size() - 4);
                entry.path = normalizedPath(path);
                result.entries.append(entry);
            }
        } while (FindNextFileW(handle, &item));
        const DWORD enumerationError = GetLastError();
        FindClose(handle);
        if (!queue->stopping.load() && enumerationError != ERROR_NO_MORE_FILES) ++unavailable;
    }
    if (unavailable) {
        result.error = result.entries.isEmpty()
            ? QStringLiteral("暂时无法读取开始菜单，可选择文件添加。")
            : QStringLiteral("部分开始菜单位置无法读取，仍可选择文件添加。");
    }
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    std::stable_sort(result.entries.begin(), result.entries.end(), [&collator](const LauncherEntry &a, const LauncherEntry &b) {
        const int comparison = collator.compare(a.name, b.name);
        return comparison ? comparison < 0 : a.path.compare(b.path, Qt::CaseInsensitive) < 0;
    });
#else
    Q_UNUSED(queue);
    result.error = QStringLiteral("请通过选择文件添加应用。");
#endif
    return result;
}

class ShellThread final : public QThread {
public:
    explicit ShellThread(std::shared_ptr<ShellQueue> queue) : state(std::move(queue)) {}
protected:
    void run() override
    {
#ifdef Q_OS_WIN
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        state->shellReady.store(SUCCEEDED(initialized));
        if (!state->stopping.load()) exec();
        if (SUCCEEDED(initialized)) CoUninitialize();
#else
        exec();
#endif
    }
private:
    std::shared_ptr<ShellQueue> state;
};
} // namespace

class LauncherShellWorker final : public QObject {
    Q_OBJECT
public:
    explicit LauncherShellWorker(std::shared_ptr<ShellQueue> state) : queue(std::move(state)), cache(4096) { iconClock.start(); }

    void pump()
    {
        LaunchRequest launchRequest;
        IconRequest iconRequest;
        bool isLaunch = false;
        {
            QMutexLocker lock(&queue->mutex);
            if (queue->stopping.load()) {
                queue->scheduled = false;
                return;
            }
            // A large catalog must not put an application launch behind every icon.
            if (!queue->launches.isEmpty()) {
                isLaunch = true;
                launchRequest = queue->launches.dequeue();
            } else if (!queue->icons.isEmpty()) {
                iconRequest = queue->icons.dequeue();
            } else {
                queue->scheduled = false;
                return;
            }
        }
        if (isLaunch) {
            open(launchRequest);
            QMutexLocker lock(&queue->mutex);
            queue->pendingLaunches.remove(launchRequest.id);
        } else {
            extract(iconRequest);
            QMutexLocker lock(&queue->mutex);
            queue->pendingIcons.remove(iconRequest.key);
        }
        if (!queue->stopping.load()) QTimer::singleShot(0, this, [this] { pump(); });
    }

signals:
    void iconReady(const QString &path, const QImage &image, quint64 revision);
    void launchFinished(const QString &id, bool accepted, const QString &error, bool cancelled);

private:
    std::shared_ptr<ShellQueue> queue;
    QCache<QString, CachedIcon> cache;
    QElapsedTimer iconClock;

    void extract(const IconRequest &request)
    {
        {
            QMutexLocker lock(&queue->mutex);
            if (queue->stopping.load() || queue->iconRevisions.value(request.identity) != request.revision) return;
        }
        if (const auto *cached = cache.object(request.key)) {
            if (!cached->image.isNull() || cached->retryAfter > iconClock.elapsed()) {
                if (!queue->stopping.load()) emit iconReady(request.path, cached->image, request.revision);
                return;
            }
            cache.remove(request.key);
        }
        QImage image;
#ifdef Q_OS_WIN
        if (queue->shellReady.load()) {
            const auto native = QDir::toNativeSeparators(request.path).toStdWString();
            SHFILEINFOW info{};
            if (SHGetFileInfoW(native.c_str(), 0, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON)) {
                if (info.hIcon) {
                    image = QImage::fromHICON(info.hIcon);
                    DestroyIcon(info.hIcon);
                }
            }
        }
#endif
        if (!image.isNull()) {
            const int pixels = qMax(1, qRound(request.size * request.dpr));
            image = image.scaled(pixels, pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            image.setDevicePixelRatio(request.dpr);
        }
        // Failed extraction is quiet for a minute, then a new visible-item request
        // may retry. Explicit refresh advances the revision and bypasses it now.
        // There is no background retry loop or per-paint filesystem operation.
        cache.insert(request.key, new CachedIcon{image, image.isNull() ? iconClock.elapsed() + 60000 : 0},
                     qMax(1, int(image.sizeInBytes() / 1024)));
        if (!queue->stopping.load()) emit iconReady(request.path, image, request.revision);
    }

    void open(const LaunchRequest &request)
    {
        bool accepted = false, cancelled = false;
        QString error;
#ifdef Q_OS_WIN
        if (!queue->shellReady.load()) {
            error = QStringLiteral("暂时无法打开应用，请重试。");
        } else {
            const bool executable = request.path.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive);
            const bool shortcut = request.path.endsWith(QLatin1String(".lnk"), Qt::CaseInsensitive);
            if (!QDir::isAbsolutePath(request.path) || (!executable && !shortcut)) {
                error = QStringLiteral("请选择程序或快捷方式。");
            } else {
                const auto native = QDir::toNativeSeparators(request.path).toStdWString();
                const auto directory = executable
                    ? QDir::toNativeSeparators(QFileInfo(request.path).absolutePath()).toStdWString()
                    : std::wstring();
                SHELLEXECUTEINFOW info{};
                info.cbSize = sizeof(info);
                info.fMask = SEE_MASK_FLAG_NO_UI;
                info.lpFile = native.c_str();
                // A shortcut owns its arguments, working directory and show state.
                info.lpDirectory = executable ? directory.c_str() : nullptr;
                info.nShow = SW_SHOWNORMAL;
                accepted = ShellExecuteExW(&info) != FALSE;
                if (!accepted) {
                    const DWORD code = GetLastError();
                    cancelled = code == ERROR_CANCELLED;
                    if (!cancelled) {
                        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND || code == ERROR_BAD_PATHNAME)
                            error = QStringLiteral("找不到应用，请重新选择位置。");
                        else if (code == ERROR_ACCESS_DENIED)
                            error = QStringLiteral("无法打开应用，请检查访问权限。");
                        else if (code == ERROR_BAD_EXE_FORMAT)
                            error = QStringLiteral("无法运行这个程序，请重新选择应用。");
                        else
                            error = QStringLiteral("无法打开应用，请重试。");
                    }
                }
            }
        }
#else
        error = QStringLiteral("此功能需要 Windows。");
#endif
        if (!queue->stopping.load()) emit launchFinished(request.id, accepted, error, cancelled);
    }
};

class LauncherShellPrivate {
public:
    std::shared_ptr<ShellQueue> queue = std::make_shared<ShellQueue>();
    ShellThread *thread = nullptr;
    LauncherShellWorker *worker = nullptr;
    QFutureWatcher<CatalogResult> *scan = nullptr;
    QList<LauncherEntry> catalog;
    bool catalogCached = false;

    void schedule()
    {
        // Called while the caller owns queue->mutex.
        if (queue->scheduled) return;
        queue->scheduled = true;
        QMetaObject::invokeMethod(worker, [worker = worker] { worker->pump(); }, Qt::QueuedConnection);
    }
};

LauncherShell::LauncherShell(QObject *parent) : QObject(parent), d(std::make_unique<LauncherShellPrivate>())
{
    qRegisterMetaType<QList<LauncherEntry>>();
    d->thread = new ShellThread(d->queue);
    d->thread->setObjectName(QStringLiteral("Silo launcher shell"));
    d->worker = new LauncherShellWorker(d->queue);
    d->worker->moveToThread(d->thread);
    connect(d->thread, &QThread::finished, d->worker, &QObject::deleteLater);
    connect(d->thread, &QThread::finished, d->thread, &QObject::deleteLater);
    connect(d->worker, &LauncherShellWorker::iconReady, this,
        [this](const QString &path, const QImage &image, quint64 revision) {
            {
                QMutexLocker lock(&d->queue->mutex);
                // A refresh can be requested after an old result was queued for
                // the GUI. Check here too, before the model can receive it.
                if (d->queue->stopping.load() || d->queue->iconRevisions.value(pathKey(path)) != revision) return;
            }
            emit iconReady(path, image);
        }, Qt::QueuedConnection);
    connect(d->worker, &LauncherShellWorker::launchFinished, this, &LauncherShell::launchFinished, Qt::QueuedConnection);
    d->thread->start();
}

LauncherShell::~LauncherShell()
{
    d->queue->stopping.store(true);
    {
        QMutexLocker lock(&d->queue->mutex);
        d->queue->icons.clear();
        d->queue->launches.clear();
        d->queue->pendingIcons.clear();
        d->queue->pendingLaunches.clear();
    }
    // Shell extensions can be slow. Let an active call finish on its own thread,
    // without keeping the UI alive or touching this object's destroyed members.
    disconnect(d->worker, nullptr, this, nullptr);
    d->thread->requestInterruption();
    d->thread->quit();
}

QList<LauncherEntry> LauncherShell::cachedCatalog() const { return d->catalog; }
bool LauncherShell::hasCatalogCache() const { return d->catalogCached; }
bool LauncherShell::catalogScanInProgress() const { return d->scan != nullptr; }

void LauncherShell::scanStartMenu()
{
    if (d->scan) return;
    auto *watcher = new QFutureWatcher<CatalogResult>(this);
    d->scan = watcher;
    connect(watcher, &QFutureWatcher<CatalogResult>::finished, this, [this, watcher] {
        const CatalogResult result = watcher->result();
        d->scan = nullptr;
        watcher->deleteLater();
        if (result.error.isEmpty() || (!d->catalogCached && !result.entries.isEmpty())) {
            // A complete empty scan is a valid new catalog; an incomplete scan
            // must not remove entries from the last usable catalog.
            d->catalog = result.entries;
            d->catalogCached = true;
        }
        emit catalogReady(d->catalogCached ? d->catalog : result.entries, result.error);
    });
    watcher->setFuture(QtConcurrent::run([queue = d->queue] { return scanPrograms(queue); }));
}

void LauncherShell::requestIcon(const QString &path, int size, qreal dpr, bool refresh)
{
    if (path.isEmpty() || d->queue->stopping.load()) return;
    IconRequest request;
    request.path = normalizedPath(path);
    request.identity = pathKey(request.path);
    request.size = qBound(16, size, 128);
    request.dpr = qBound(qreal(1), dpr, qreal(4));
    QMutexLocker lock(&d->queue->mutex);
    if (refresh) {
        ++d->queue->iconRevisions[request.identity];
        // Drop obsolete queued sizes as well. A currently executing shell call
        // is allowed to finish, but its old revision will not reach the UI.
        for (auto it = d->queue->icons.begin(); it != d->queue->icons.end();) {
            if (it->identity == request.identity) {
                d->queue->pendingIcons.remove(it->key);
                it = d->queue->icons.erase(it);
            } else ++it;
        }
    }
    request.revision = d->queue->iconRevisions.value(request.identity);
    request.key = request.identity + QLatin1Char(':') + QString::number(request.size)
        + QLatin1Char('@') + QString::number(request.dpr, 'f', 2)
        + QLatin1Char('#') + QString::number(request.revision);
    if (d->queue->pendingIcons.contains(request.key)) return;
    d->queue->pendingIcons.insert(request.key);
    d->queue->icons.enqueue(request);
    d->schedule();
}

void LauncherShell::launch(const QString &id, const QString &path)
{
    if (id.isEmpty() || d->queue->stopping.load()) return;
    QMutexLocker lock(&d->queue->mutex);
    if (d->queue->pendingLaunches.contains(id)) return;
    d->queue->pendingLaunches.insert(id);
    d->queue->launches.enqueue({id, normalizedPath(path)});
    d->schedule();
}

#include "LauncherShell.moc"
