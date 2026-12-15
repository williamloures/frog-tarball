#include "core/AppManager.h"
#include "core/Paths.h"
#include "gui/MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("frog-tarball"));
    QApplication::setApplicationDisplayName(QStringLiteral("Frog Tarball"));
    QApplication::setApplicationVersion(QStringLiteral(FROG_TARBALL_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("frog-tarball"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/frog-tarball.svg")));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Manage GitHub tarball desktop applications and Steam Proton builds."));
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

    tu::AppManager manager(paths);
    tu::MainWindow window(&manager);
    window.show();
    return app.exec();
}
