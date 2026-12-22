#include "LauncherStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <utility>

namespace {
struct ReadResult {
    QList<LauncherEntry> entries;
    QString error;
};

bool validPath(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    return !path.contains(QChar::Null) && QDir::isAbsolutePath(path)
        && (suffix == QStringLiteral("exe") || suffix == QStringLiteral("lnk"));
}

ReadResult readEntries(const QString &path)
{
    ReadResult result;
    QFile file(path);
    if (!file.exists()) return result;
    if (!file.open(QIODevice::ReadOnly)) {
        result.error = QStringLiteral("无法读取应用列表，请重试。\n%1").arg(file.errorString());
        return result;
    }
    if (file.size() > 4 * 1024 * 1024) {
        result.error = QStringLiteral("应用列表文件过大，原文件已保留。");
        return result;
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (file.error() != QFileDevice::NoError || parseError.error != QJsonParseError::NoError || !document.isObject()) {
        result.error = QStringLiteral("无法读取应用列表，原文件已保留。请修复文件后重试。");
        return result;
    }
    const auto root = document.object();
    if (!root.value(QStringLiteral("version")).isDouble()
        || root.value(QStringLiteral("version")).toDouble() != 1.0) {
        result.error = QStringLiteral("暂不支持此应用列表版本，原文件已保留。");
        return result;
    }
    if (!root.value(QStringLiteral("entries")).isArray()) {
        result.error = QStringLiteral("应用列表格式不完整，原文件已保留。");
        return result;
    }
    QSet<QString> ids, paths;
    const auto array = root.value(QStringLiteral("entries")).toArray();
    for (const auto &value : array) {
        const auto object = value.toObject();
        LauncherEntry entry{object.value(QStringLiteral("id")).toString(),
                            object.value(QStringLiteral("name")).toString().trimmed(),
                            QDir::fromNativeSeparators(object.value(QStringLiteral("path")).toString())};
        entry.path = QDir::cleanPath(entry.path);
        const auto key = entry.path.toCaseFolded();
        if (!value.isObject() || entry.id.isEmpty() || entry.name.isEmpty()
            || !validPath(entry.path) || ids.contains(entry.id) || paths.contains(key)) {
            result.entries.clear();
            result.error = QStringLiteral("应用列表中有无效或重复的记录，原文件已保留。");
            return result;
        }
        ids.insert(entry.id);
        paths.insert(key);
        result.entries.append(std::move(entry));
    }
    return result;
}

QString writeEntries(const QString &path, const QList<LauncherEntry> &entries)
{
    QJsonArray array;
    for (const auto &entry : entries) {
        array.append(QJsonObject{{QStringLiteral("id"), entry.id},
                                 {QStringLiteral("name"), entry.name},
                                 {QStringLiteral("path"), entry.path}});
    }
    const auto bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                                {QStringLiteral("entries"), array}}).toJson(QJsonDocument::Indented);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return QStringLiteral("无法创建应用数据文件夹，请检查权限后重试。");
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return QStringLiteral("应用列表未能保存，请重试。\n%1").arg(file.errorString());
    return {};
}
}

LauncherStore::LauncherStore(QObject *parent)
    : QObject(parent), m_worker(new QObject), m_path(storagePath())
{
    qRegisterMetaType<LauncherEntry>();
    qRegisterMetaType<QList<LauncherEntry>>();
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
}

LauncherStore::~LauncherStore()
{
    m_thread.quit();
    m_thread.wait();
}

QString LauncherStore::storagePath()
{
    const QString overridePath = qEnvironmentVariable("SILO_DATA_DIR");
    const QString directory = overridePath.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) : overridePath;
    return QDir(directory).filePath(QStringLiteral("launcher.json"));
}

bool LauncherStore::busy() const { return m_loading || m_saving || m_pending.has_value(); }

void LauncherStore::load()
{
    if (busy()) return;
    m_loading = true;
    m_writable = false;
    const QString path = m_path;
    QMetaObject::invokeMethod(m_worker, [this, path] {
        const auto result = readEntries(path);
        QMetaObject::invokeMethod(this, [this, result] {
            m_loading = false;
            m_writable = result.error.isEmpty();
            if (m_writable) m_savedRevision = 0;
            emit loaded(result.entries, result.error);
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void LauncherStore::save(const QList<LauncherEntry> &entries, quint64 revision)
{
    if (!m_writable || revision <= m_savedRevision) return;
    if (m_saving && revision <= m_runningRevision) return;
    if (m_pending && revision < m_pending->revision) return;
    m_pending = SaveRequest{entries, revision};
    startNextSave();
}

void LauncherStore::startNextSave()
{
    if (m_saving || m_loading || !m_writable || !m_pending) return;
    const auto request = std::move(*m_pending);
    m_pending.reset();
    m_saving = true;
    m_runningRevision = request.revision;
    const QString path = m_path;
    QMetaObject::invokeMethod(m_worker, [this, path, request] {
        const auto error = writeEntries(path, request.entries);
        QMetaObject::invokeMethod(this, [this, revision = request.revision, error] {
            m_saving = false;
            if (error.isEmpty()) m_savedRevision = qMax(m_savedRevision, revision);
            emit saved(revision, error);
            startNextSave();
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}