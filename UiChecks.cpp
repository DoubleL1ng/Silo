#include "MainWindow.h"
#include "CaptureTool.h"
#include "ClipboardService.h"
#include "HistoryDetail.h"
#include "HistoryModel.h"
#include "HistoryRepository.h"
#include "ImageViewer.h"
#include "SettingsDialog.h"
#include "TrayIcon.h"
#include "ThemeManager.h"
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QEventLoop>
#include <QFile>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QStackedWidget>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>

int runUiChecks()
{
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/seguisym.ttf"));
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/msyh.ttc"));
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/segoeui.ttf"));
    QTemporaryDir data(QDir(QCoreApplication::applicationDirPath()).filePath("ui-data-XXXXXX"));
    qputenv("SILO_DATA_DIR", data.path().toUtf8()); qputenv("SILO_DISABLE_HOTKEYS", "1");
    const auto output = QDir(QCoreApplication::applicationDirPath()).filePath("ui-check"); QDir().mkpath(output);
    auto wait = [](int ms = 80) { QEventLoop loop; QTimer::singleShot(ms, &loop, &QEventLoop::quit); loop.exec(); QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); };
    QJsonArray checks; int failures = 0; QJsonObject diagnostics;
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &message) {
        QFile log(QDir(QCoreApplication::applicationDirPath()).filePath("ui-check/qt.log"));
        if (log.open(QIODevice::Append)) log.write(message.toUtf8() + '\n');
    });
    auto check = [&](QString name, bool passed) {
        checks.append(QJsonObject{{"check", name}, {"passed", passed}}); if (!passed) ++failures;
        QFile progress(QDir(output).filePath("progress.json"));
        if (progress.open(QIODevice::WriteOnly)) progress.write(QJsonDocument(checks).toJson());
    };
    {
        MainWindow window; window.show(); wait(250);
        check("background startup reaches ready state", window.model->ready);
        HistoryEntry text; text.type = ContentType::Html; text.hasPlain = true; text.plain = QStringLiteral("  侧影示例\r\n\t保留缩进、换行与格式。\r\n"); text.html = QStringLiteral("<b>侧影示例</b><p>保留缩进、换行与格式。</p>"); text.fingerprint = contentFingerprint(text);
        window.model->add(text);
        HistoryEntry image; image.type = ContentType::Image; image.image = QImage(960, 540, QImage::Format_ARGB32); image.image.fill(Qt::transparent);
        { QPainter p(&image.image); p.fillRect(50, 50, 860, 440, QColor("#cbdff7")); p.setPen(QColor("#005fb8")); QFont font; font.setPixelSize(42); p.setFont(font); p.drawText(image.image.rect(), Qt::AlignCenter, QStringLiteral("Silo · 图片预览")); }
        image.imageSize = image.image.size(); image.thumbnail = image.image.scaled(640, 280, Qt::KeepAspectRatio, Qt::SmoothTransformation); image.fingerprint = contentFingerprint(image); window.model->add(image);
        HistoryEntry file; file.type = ContentType::Files; file.urls = {QUrl::fromLocalFile(QCoreApplication::applicationFilePath()), QUrl::fromLocalFile(data.filePath("missing.txt"))}; file.fingerprint = contentFingerprint(file); window.model->add(file);
        QString textId, imageId, fileId;
        for (const auto &entry : window.model->snapshot()) {
            if (entry.type == ContentType::Html) textId = entry.id;
            if (entry.type == ContentType::Image) imageId = entry.id;
            if (entry.type == ContentType::Files) fileId = entry.id;
        }
        window.model->favorite(textId); window.showPanel(true); wait();
        check("default panel width and content fit", window.panel->width() == 336 && window.list->width() > 250 && window.panel->isVisible());
        window.grab().save(QDir(output).filePath("sidebar-light.png"));
        window.toggleSearch(); window.search->setText(QStringLiteral("侧影")); wait(180);
        check("Chinese query reaches matching stable ID", window.model->matches() == 1 && window.model->idAt(window.model->index(0)) == textId);
        window.resetFilter();
        window.showDetail(textId); wait();
        auto *body = window.detail->findChild<QPlainTextEdit *>();
        check("HTML detail uses safe derived plain text", body && body->isReadOnly() && body->toPlainText().contains(QStringLiteral("侧影示例")) && !body->toPlainText().contains("<b>"));
        const int beforeCopy = window.model->count(); window.copyEntry(textId); wait();
        const auto *mime = QApplication::clipboard()->mimeData();
        check("history copy restores HTML and original plain without adding a row", mime && mime->text() == text.plain && mime->html() == text.html && window.model->count() == beforeCopy);
        QApplication::clipboard()->setText(QStringLiteral("紧接内部回填的外部复制"));
        check("immediate external clipboard change is captured", window.model->count() == beforeCopy + 1);
        window.detail->close();
        window.showDetail(imageId); wait();
        auto *viewer = window.detail->findChild<ImageViewer *>(); if (viewer) viewer->canvas->setZoom(1);
        check("image detail supports physical 100 percent", viewer && viewer->canvas->zoom() == 1 && viewer->canvas->hasImage());
        window.detail->close(); window.showDetail(fileId); wait(160);
        check("file detail retains a missing path", window.detail->findChildren<QListWidget *>().size() == 1);
        window.detail->close();
        window.tray->openSettingsDialog(3); wait();
        SettingsDialog *settings = nullptr;
        for (auto *widget : QApplication::topLevelWidgets()) if (auto *candidate = qobject_cast<SettingsDialog *>(widget)) settings = candidate;
        check("settings has five navigation pages", settings && settings->pages->count() == 5);
        if (settings) {
            settings->theme->setCurrentIndex(settings->theme->findData("dark")); wait();
            diagnostics["previewWindowTheme"] = window.themeMode;
            diagnostics["previewFieldTheme"] = settings->theme->currentData().toString();
            diagnostics["previewHasDraft"] = settings->hasDraft();
            check("appearance draft previews live", window.themeMode == "dark" && settings->hasDraft());
            settings->grab().save(QDir(output).filePath("settings-dark.png"));
            settings->reject(); wait();
            diagnostics["cancelWindowTheme"] = window.themeMode;
            diagnostics["cancelStoredTheme"] = ThemeManager::themeModeFromSettings();
            check("cancel restores committed appearance", window.themeMode == ThemeManager::themeModeFromSettings());
        }
        window.previewAppearance("dark", 336); window.showPanel(true); wait(); window.grab().save(QDir(output).filePath("sidebar-dark.png"));
        window.capture->showPreview(image.image); wait();
        auto *preview = window.capture->preview.data();
        check("one nonmodal capture preview", preview && !preview->isModal());
        if (preview) {
            preview->grab().save(QDir(output).filePath("capture-preview.png"));
            window.capture->begin(false, true); window.capture->cancelSelection(); wait();
            check("cancel retake returns original preview and image", window.capture->preview == preview && window.capture->currentImage == image.image && preview->isVisible());
            preview->close(); wait();
            check("closing preview releases capture session", !window.capture->busy() && window.capture->currentImage.isNull());
        }
        window.pauseRecording();
        check("pause state synchronized with saved configuration", window.clipboard->paused && AppSettings::createSettings().value("history/paused").toBool());
        window.model->remove(fileId); check("deleted detail target unavailable", !window.model->find(fileId)); window.model->undoRemove(); check("undo restores same stable target", window.model->find(fileId) != nullptr);
        window.drainSaves(1500);
    }
    QFile report(QDir(output).filePath("results.json"));
    if (report.open(QIODevice::WriteOnly)) report.write(QJsonDocument(QJsonObject{{"failures", failures}, {"diagnostics", diagnostics}, {"mode", "Qt offscreen; no native desktop capture or native file dialog walkthrough"}, {"checks", checks}}).toJson());
    return failures ? 1 : 0;
}
