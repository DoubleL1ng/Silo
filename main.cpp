#include "MainWindow.h"
#include "AppSettings.h"
#include <QApplication>
#include <QDebug>
#include <QFont>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>

namespace {
constexpr auto kInstanceServerName = "Silo_single_instance";

// 连接到已运行实例并发出唤起信号；连接失败说明没有实例在运行。
bool notifyRunningInstance()
{
    QLocalSocket socket;
    socket.connectToServer(QString::fromLatin1(kInstanceServerName));
    if (!socket.waitForConnected(300)) {
        return false;
    }
    socket.write("activate");
    socket.waitForBytesWritten(300);
    socket.disconnectFromServer();
    return true;
}
} // namespace

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);

    QFont baseFont;
    baseFont.setFamilies({QStringLiteral("Segoe UI Variable Text"),
                          QStringLiteral("Microsoft YaHei UI"),
                          QStringLiteral("Microsoft YaHei")});
    baseFont.setPixelSize(14);
    a.setFont(baseFont);

    a.setOrganizationName(AppSettings::kOrganization);
    a.setApplicationName(QStringLiteral("Silo"));
    a.setApplicationDisplayName(QStringLiteral("\u4fa7\u5f71"));

    if (notifyRunningInstance()) {
        // 已有实例在运行：已通知其唤起主窗口，本进程退出。
        return 0;
    }

    QLocalServer::removeServer(QString::fromLatin1(kInstanceServerName));
    auto *instanceServer = new QLocalServer(&a);
    if (!instanceServer->listen(QString::fromLatin1(kInstanceServerName))) {
        qWarning() << "[SingleInstance] local server listen failed:"
                   << instanceServer->errorString();
    }

    const QIcon appIcon(QStringLiteral(":/icons/silo_logo.ico"));
    if (!appIcon.isNull()) {
        a.setWindowIcon(appIcon);
    }
    a.setQuitOnLastWindowClosed(false);// 允许关闭主窗口后继续在系统托盘运行
    MainWindow w;
    QObject::connect(instanceServer, &QLocalServer::newConnection, &w, [instanceServer, &w]() {
        QLocalSocket *client = instanceServer->nextPendingConnection();
        if (client) {
            client->deleteLater();
        }
        w.activateFromSecondInstance();
    });
    w.show(); // 启动时显示主窗口，用户可以选择将其靠边隐藏
    return a.exec();
}
