#include "MainWindow.h"
#include "HistoryModel.h"
#include "HistoryRepository.h"
#include "SettingsDialog.h"
#include "TrayIcon.h"
#include "DockStrip.h"
#include "AppSettings.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QToolButton>
#include <QDebug>

static void settle(int ms = 80) { QEventLoop loop; QTimer::singleShot(ms, &loop, &QEventLoop::quit); loop.exec(); }
static HistoryEntry sample(const QString &text) {
    HistoryEntry entry; entry.plain = text; entry.hasPlain = true; entry.fingerprint = contentFingerprint(entry); return entry;
}
int runFixChecks()
{
    QTemporaryDir data(QDir(QCoreApplication::applicationDirPath()).filePath("fix-data-XXXXXX"));
    qputenv("SILO_DATA_DIR", data.path().toUtf8()); qputenv("SILO_DISABLE_HOTKEYS", "1");
    auto settings = AppSettings::createSettings(); settings.setValue("ui/onboardingDismissed", true); settings.setValue(AppSettings::kSidebarPinned, true); settings.sync();
    QJsonArray checks; int failures = 0;
    auto check = [&](const char *name, bool ok) { checks.append(QJsonObject{{"check", name}, {"passed", ok}}); if (!ok) ++failures; };
    {
        HistoryRepository repo(data.filePath("revision")); HistoryModel model; model.setLoaded({});
        model.add(sample("durable-a")); model.add(sample("durable-b"));
        model.saved(repo.save(model.snapshot(), model.revision, model.generation));
        auto id = model.snapshot().first().id; auto other = model.snapshot().last().id;
        int resets = 0; QObject::connect(&model, &QAbstractItemModel::modelReset, &model, [&] { ++resets; });
        model.use(id); model.favorite(id);
        bool durable = model.unsavedCount() == 0 && model.find(id)->contentCommitted && model.find(other)->contentCommitted
            && model.find(id)->state == SaveState::Saved && model.find(other)->state == SaveState::Saved && resets == 0 && model.hasPendingChanges();
        SaveResult failure; failure.revision = model.revision; failure.generation = model.generation; failure.error = "simulated metadata failure"; failure.attemptedIds = {id, other}; model.saved(failure);
        check("use/star and metadata failure preserve durable facts without reset", durable && model.find(other)->state == SaveState::Saved && model.unsavedCount() == 0);
        model.saved(repo.save(model.snapshot(), model.revision, model.generation));
        model.add(sample("new payload")); auto newest = model.snapshot().first().id;
        for (const auto &entry : model.snapshot()) if (entry.plain == "new payload") newest = entry.id;
        auto oldResult = repo.save(model.snapshot(), model.revision, model.generation);
        model.use(newest); model.favorite(newest); model.saved(oldResult);
        check("older success commits payload but leaves newer metadata dirty", model.hasPendingChanges() && model.find(newest)->contentCommitted
            && model.find(newest)->metadataRevision > model.find(newest)->committedRevision && model.unsavedCount() == 0);
        model.saved(repo.save(model.snapshot(), model.revision, model.generation));
        bool clean = !model.hasPendingChanges();
        auto entries = model.snapshot(); for (const auto &entry : entries) model.remove(entry.id);
        bool emptyDirty = model.snapshot().isEmpty() && model.hasPendingChanges();
        model.saved(repo.save(model.snapshot(), model.revision, model.generation));
        check("deleting final row submits and reloads an empty index", clean && emptyDirty && !model.hasPendingChanges() && repo.load().entries.isEmpty());
    }
    {
        MainWindow window; window.show(); settle(250);
        window.previewAppearance("light", 300); settle();
        check("300px toolbar icons and equal capture buttons fit", window.panel->width() == 300 && !window.github->icon().isNull()
            && window.github->x() < window.themeButton->x() && window.themeButton->x() < window.pin->x() && window.pin->x() < window.settingsButton->x()
            && window.settingsButton->geometry().right() <= 284 && window.findChildren<QPushButton *>("captureActionButton").size() == 2
            && window.findChildren<QPushButton *>("captureActionButton")[0]->width() == window.findChildren<QPushButton *>("captureActionButton")[1]->width());
        window.model->add(sample("quiet feedback")); settle(250);
        const auto listGeometry = window.list->geometry(); window.showFeedback(QStringLiteral("已复制")); settle(20);
        check("copy toast leaves list geometry unchanged", listGeometry == window.list->geometry() && window.feedback->isVisible());
        window.searchArea->show(); window.search->setText("quiet"); settle(150);
        const auto fullSize = window.panel->size(); window.dockPanel(); settle(45);
        const qreal partial = window.progress;
        bool during = partial > 0 && partial < 1 && window.panel->isVisible() && window.panel->size() == fullSize && window.search->text() == "quiet";
        window.showPanel(true); const qreal reversed = window.progress; settle(220);
        check("reversal keeps fixed panel visible and continues current progress", during && qAbs(partial - reversed) < .02 && window.progress == 1 && window.panel->size() == fullSize);
        window.dockPanel(); settle(230);
        check("collapse shows separate strip and clears query only at completion", !window.isVisible() && window.dockStrip->isVisible() && window.search->text().isEmpty() && window.dockStrip->width() <= 20);
        window.showPanel(true); settle(220);
        SettingsDialog dialog; dialog.showPage(3); dialog.show(); settle();
        bool compact = true;
        for (auto *spin : dialog.findChildren<QSpinBox *>()) compact &= spin->buttonSymbols() == QAbstractSpinBox::NoButtons && spin->height() >= 32 && spin->height() <= 36 && spin->width() <= 96 && !spin->keyboardTracking();
        auto *advanced = dialog.findChild<QToolButton *>("advancedToggle"); auto *body = dialog.findChild<QWidget *>("advancedBody");
        bool hidden = body->isHidden(); advanced->click(); settle();
        check("compact numeric controls and genuine advanced disclosure", compact && hidden && !body->isHidden() && !dialog.hasDraft() && !dialog.themeExample->styleSheet().isEmpty());
        if (!compact || !hidden || body->isHidden() || dialog.hasDraft()) {
            QJsonArray fields; for (auto *spin : dialog.findChildren<QSpinBox *>()) fields.append(QJsonObject{{"w", spin->width()}, {"h", spin->height()}, {"buttons", int(spin->buttonSymbols())}, {"tracking", spin->keyboardTracking()}});
            checks.append(QJsonObject{{"numericDiagnostics", fields}, {"hiddenBefore", hidden}, {"hiddenAfter", body->isHidden()}, {"draft", dialog.hasDraft()}});
        }
        dialog.width->setFocus(); auto *editor = dialog.width->findChild<QLineEdit *>(); editor->setText("321");
        bool deferred = dialog.width->value() != 321;
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier); QCoreApplication::sendEvent(dialog.width, &enter);
        check("numeric Enter commits value without accepting dialog", deferred && dialog.width->value() == 321 && dialog.isVisible() && dialog.hasDraft());
        int previews = 0; QObject::connect(&dialog, &SettingsDialog::appearancePreview, &dialog, [&](const QString &, int) { ++previews; });
        for (int i = 330; i < 350; ++i) dialog.width->setValue(i);
        bool coalesced = previews == 0; settle(110);
        check("width preview coalesces edits at 80ms", coalesced && previews == 1);
        dialog.externalTheme("dark"); dialog.reject(); settle(100);
        window.drainSaves(2000);
    }
    QFile report(QDir(QCoreApplication::applicationDirPath()).filePath("fix-check.json"));
    if (report.open(QIODevice::WriteOnly)) report.write(QJsonDocument(QJsonObject{{"failures", failures}, {"checks", checks}, {"platform", QGuiApplication::platformName()}}).toJson());
    return failures ? 1 : 0;
}

int runExitCheck(QApplication &app, bool trayExit)
{
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &message) { QFile file(QDir(QCoreApplication::applicationDirPath()).filePath("exit-trace.log")); if (file.open(QIODevice::Append)) file.write(message.toUtf8() + '\n'); });
    qInfo() << "exit check start" << trayExit;
    QTemporaryDir data(QDir(QCoreApplication::applicationDirPath()).filePath("exit-data-XXXXXX"));
    qputenv("SILO_DATA_DIR", data.path().toUtf8()); qputenv("SILO_DISABLE_HOTKEYS", "1");
    auto settings = AppSettings::createSettings(); settings.setValue("ui/onboardingDismissed", true); settings.sync();
    MainWindow window; window.show();
    qInfo() << "window created";
    bool triggered = false, timedOut = false;
    QTimer poll; poll.setInterval(30);
    QObject::connect(&poll, &QTimer::timeout, &window, [&] {
        if (triggered) return;
        qInfo() << "poll";
        if (trayExit) {
            auto *tray = window.findChild<TrayIcon *>();
            qInfo() << "tray found" << (tray != nullptr);
            if (!tray) { app.exit(3); return; }
            auto *action = tray->menu()->findChild<QAction *>("exitApplication");
            if (!action) return;
            triggered = true; qInfo() << "trigger tray exit"; action->trigger(); qInfo() << "trigger returned";
        } else {
            auto *tray = window.findChild<TrayIcon *>(); if (!tray) { app.exit(3); return; } tray->openSettingsDialog(4);
            for (auto *widget : QApplication::topLevelWidgets()) if (auto *dialog = qobject_cast<SettingsDialog *>(widget)) {
                if (auto *button = dialog->findChild<QPushButton *>("exitApplication")) { triggered = true; button->click(); break; }
            }
        }
    });
    QTimer::singleShot(250, &poll, [&] { poll.start(); });
    QTimer::singleShot(5000, &window, [&] { timedOut = true; app.exit(2); });
    const int code = app.exec();
    qInfo() << "event loop returned" << code;
    QFile report(QDir(QCoreApplication::applicationDirPath()).filePath(trayExit ? "exit-tray.json" : "exit-window.json"));
    if (report.open(QIODevice::WriteOnly)) report.write(QJsonDocument(QJsonObject{{"triggered", triggered}, {"timedOut", timedOut}, {"eventLoopExitCode", code}}).toJson());
    return triggered && !timedOut && code == 0 ? 0 : 1;
}

// The desktop inspection API excludes Qt::Tool windows. Only this isolated
// walkthrough uses an ordinary top-level frame; all panel code stays identical.
int runNativeCheck(QApplication &app)
{
    QTemporaryDir data(QDir(QCoreApplication::applicationDirPath()).filePath("native-walk-XXXXXX"));
    qputenv("SILO_DATA_DIR", data.path().toUtf8()); qunsetenv("SILO_DISABLE_HOTKEYS");
    auto settings = AppSettings::createSettings(); settings.setValue("ui/onboardingDismissed", true);
    settings.setValue(AppSettings::kSidebarPinned, true); settings.setValue("sidebar/width", 300); settings.setValue(AppSettings::kThemeMode, "light"); settings.sync();
    HistoryEntry entry = sample(QStringLiteral("侧影界面检查：复制与收藏")); entry.id = "native-sample"; entry.createdAt = entry.lastCapturedAt = entry.retentionBaseAt = QDateTime::currentMSecsSinceEpoch();
    HistoryRepository repository; const auto saved = repository.save({entry}, 1, 0); if (!saved.error.isEmpty()) return 2;
    MainWindow window; window.setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Window); window.show();
    return app.exec();
}
