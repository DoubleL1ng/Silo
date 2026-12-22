#include "MainWindow.h"
#include "AppSettings.h"
#include "PopupMenuStyle.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QFont>
#include <QIcon>
#include <QImageReader>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QThread>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
int runCoreChecks();
int runUiChecks();
int runFixChecks();
int runExitCheck(QApplication &, bool);
int runNativeCheck(QApplication &);
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setStyle(new PopupMenuStyle);
    QImageReader::setAllocationLimit(256);
    app.setOrganizationName(AppSettings::kOrganization); app.setApplicationName(AppSettings::kApplication);
    app.setApplicationDisplayName(QStringLiteral("侧影")); app.setApplicationVersion(QStringLiteral(SILO_VERSION));
    app.setQuitOnLastWindowClosed(false); app.setWindowIcon(QIcon(QStringLiteral(":/icons/silo_logo.ico")));
    QFont font;
    font.setFamilies({QStringLiteral("Noto Sans SC"), QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Microsoft YaHei"), QStringLiteral("Segoe UI")});
    font.setPixelSize(14);
    font.setWeight(QFont::Normal);
    font.setHintingPreference(QFont::PreferNoHinting);
    font.setStyleStrategy(static_cast<QFont::StyleStrategy>(
        QFont::PreferAntialias | QFont::NoSubpixelAntialias | QFont::PreferOutline));
    app.setFont(font);
    if (app.arguments().contains(QStringLiteral("--self-check"))) return runCoreChecks();
    if (app.arguments().contains(QStringLiteral("--ui-check"))) return runUiChecks();
    if (app.arguments().contains(QStringLiteral("--fix-check"))) return runFixChecks();
    if (app.arguments().contains(QStringLiteral("--exit-check=tray"))) return runExitCheck(app, true);
    if (app.arguments().contains(QStringLiteral("--exit-check=window"))) return runExitCheck(app, false);
    if (app.arguments().contains(QStringLiteral("--native-check"))) return runNativeCheck(app);
    QByteArray scope = qgetenv("USERPROFILE") + qgetenv("SILO_DATA_DIR");
#ifdef Q_OS_WIN
    DWORD session = 0; ProcessIdToSessionId(GetCurrentProcessId(), &session); scope += QByteArray::number(session);
#endif
    const QString name = "Silo_" + QString::fromLatin1(QCryptographicHash::hash(scope, QCryptographicHash::Sha256).toHex().left(24));
    const QString lockDir = qEnvironmentVariableIsEmpty("SILO_DATA_DIR") ? QStandardPaths::writableLocation(QStandardPaths::TempLocation) : qEnvironmentVariable("SILO_DATA_DIR");
    QDir().mkpath(lockDir);
    QLockFile lock(QDir(lockDir).filePath(name + ".lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock()) {
        if (lock.error() != QLockFile::LockFailedError) {
            QMessageBox::critical(nullptr, QStringLiteral("无法启动侧影"), QStringLiteral("无法访问临时文件夹，请检查文件夹权限后重试。")); return 1;
        }
        for (int attempt = 0; attempt < 10; ++attempt) {
            QLocalSocket socket; socket.connectToServer(name);
            if (socket.waitForConnected(150)) { socket.write("activate"); socket.waitForBytesWritten(200); return 0; }
            QThread::msleep(100);
        }
        QMessageBox::warning(nullptr, QStringLiteral("侧影正在运行"), QStringLiteral("暂时无法显示窗口，请稍后点击任务栏右下角的侧影图标。")); return 1;
    }
    QLocalServer server; server.setSocketOptions(QLocalServer::UserAccessOption);
    // Only the lock owner may remove a stale endpoint.
    QLocalServer::removeServer(name);
    if (!server.listen(name)) { QMessageBox::critical(nullptr, QStringLiteral("无法启动侧影"), QStringLiteral("无法完成启动，请稍后重试。\n%1").arg(server.errorString())); return 1; }
    MainWindow window;
    QObject::connect(&server, &QLocalServer::newConnection, &window, [&] {
        while (auto *socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            socket->disconnectFromServer(); socket->deleteLater(); window.activateFromSecondInstance();
        }
    });
    window.show();
    window.activateFromSecondInstance();
    return app.exec();
}
