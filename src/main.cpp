#include "core/AppManager.h"
#include "core/Paths.h"
#include "gui/MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDir>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("frog-tarball"));
    QApplication::setApplicationDisplayName(QStringLiteral("Frog Tarball"));
    QApplication::setApplicationVersion(QStringLiteral(FROG_TARBALL_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("frog-tarball"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/frog-tarball.svg")));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Install and update GitHub tarball apps and Steam Proton builds."));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption rootOpt(
        QStringLiteral("root"),
        QStringLiteral("Sandbox root directory (redirects apps, configs, .desktop files, icons, and Proton tools)."),
        QStringLiteral("dir"));
    parser.addOption(rootOpt);
    parser.process(app);

    QString rootDir = parser.value(rootOpt);
    if (rootDir.isEmpty()) {
        rootDir = qEnvironmentVariable("FROG_TARBALL_ROOT");
    }

    const tu::Paths paths =
        rootDir.isEmpty() ? tu::Paths::fromUserSettings() : tu::Paths::fromRoot(rootDir);

    // Single-instance guard scoped per sandbox root (matching SingleMainWindow=true).
    const QString scopeKey = paths.isSandboxed ? paths.sandboxRoot : QStringLiteral("default");
    const QString scopeHash = QString::fromLatin1(
        QCryptographicHash::hash(scopeKey.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
    const QString serverName = QStringLiteral("frog-tarball-%1").arg(scopeHash);
    const QString lockDir = QDir(paths.cacheBaseDir).filePath(QStringLiteral("frog-tarball"));
    QDir().mkpath(lockDir);

    QLockFile lockFile(QDir(lockDir).filePath(QStringLiteral("%1.lock").arg(serverName)));
    lockFile.setStaleLockTime(0);
    if (!lockFile.tryLock(150)) {
        // Another instance is active for this scope — nudge it to raise its window and exit.
        QLocalSocket sock;
        sock.connectToServer(serverName);
        if (sock.waitForConnected(400)) {
            sock.write("ACTIVATE\n");
            sock.flush();
            sock.waitForBytesWritten(400);
            sock.disconnectFromServer();
        }
        return 0;
    }

    QLocalServer::removeServer(serverName);
    QLocalServer instanceServer;
    instanceServer.listen(serverName);

    tu::AppManager manager(paths);
    tu::MainWindow window(&manager);

    QObject::connect(&instanceServer, &QLocalServer::newConnection, &window, [&]() {
        while (QLocalSocket* client = instanceServer.nextPendingConnection()) {
            client->deleteLater();
        }
        window.setWindowState((window.windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
        window.show();
        window.raise();
        window.activateWindow();
    });

    QObject::connect(&window, &tu::MainWindow::aboutToRelaunch, &app, [&]() {
        instanceServer.close();
        QLocalServer::removeServer(serverName);
        lockFile.unlock();
    });

    window.show();
    const int rc = app.exec();
    instanceServer.close();
    QLocalServer::removeServer(serverName);
    lockFile.unlock();
    return rc;
}
