#include "FileSaver.h"
#include "AppSettings.h"
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageWriter>
#include <QPainter>
#include <QSaveFile>
#include <QtConcurrentRun>

void FileSaver::chooseAndSave(QWidget *owner, const QImage &image,
                             std::function<void(QString, QString)> finished)
{
    if (image.isNull()) { finished({}, QStringLiteral("原图无法读取，请重试。")); return; }
    const auto settings = AppSettings::createSettings();
    const QString format = AppSettings::normalizeSaveFormat(settings.value(AppSettings::kSaveFormat, "PNG").toString());
    const auto name = QStringLiteral("Silo_%1.%2").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz"), format.toLower());
    QString filter = format == "PNG" ? QStringLiteral("PNG 图片 (*.png)") : QStringLiteral("JPEG 图片 (*.jpg *.jpeg)");
    QString path = QFileDialog::getSaveFileName(owner, QStringLiteral("保存图片"),
        QDir(settings.value(AppSettings::kSavePath, AppSettings::defaultSavePath()).toString()).filePath(name),
        QStringLiteral("PNG 图片 (*.png);;JPEG 图片 (*.jpg *.jpeg)"), &filter);
    if (path.isEmpty()) { finished({}, {}); return; }
    if (QFileInfo(path).suffix().isEmpty()) path += filter.startsWith("PNG") ? ".png" : ".jpg";
    const auto suffix = QFileInfo(path).suffix().toLower();
    if (suffix != "png" && suffix != "jpg" && suffix != "jpeg") {
        finished({}, QStringLiteral("请选择 PNG 或 JPEG 图片格式。")); return;
    }
    using Result = QPair<QString, QString>;
    auto *watcher = new QFutureWatcher<Result>(owner);
    QObject::connect(watcher, &QFutureWatcher<Result>::finished, owner, [watcher, finished] {
        const auto result = watcher->result();
        finished(result.first, result.second);
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([image, path, suffix]() -> Result {
        QImage output = image;
        if (suffix != "png" && image.hasAlphaChannel()) {
            output = QImage(image.size(), QImage::Format_RGB32);
            output.fill(Qt::white);
            QPainter painter(&output); painter.drawImage(0, 0, image);
        }
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly)) return {{}, QStringLiteral("无法写入此位置：%1").arg(file.errorString())};
        QImageWriter writer(&file, suffix == "png" ? "PNG" : "JPEG");
        if (!writer.write(output)) return {{}, QStringLiteral("图片保存失败：%1").arg(writer.errorString())};
        if (!file.commit()) return {{}, QStringLiteral("未能保存图片：%1").arg(file.errorString())};
        return {path, suffix == "png" || !image.hasAlphaChannel() ? QString() : QStringLiteral("JPEG 不支持透明，透明区域已保存为白色。")};
    }));
}
