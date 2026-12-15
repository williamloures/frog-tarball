#include "core/DesktopIntegration.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

namespace tu {

namespace {

bool hasPngMagic(const QByteArray& bytes) {
    static const QByteArray kPngSig("\x89PNG\r\n\x1a\n", 8);
    return bytes.size() >= kPngSig.size() && bytes.startsWith(kPngSig);
}

} // namespace

bool DesktopIntegration::isPngIcon(const AppSpec& app, const QByteArray& bytes) {
    if (!bytes.isEmpty()) {
        return hasPngMagic(bytes);
    }
    if (!app.desktop.embeddedIconPath.isEmpty()) {
        return app.desktop.embeddedIconPath.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive);
    }
    return app.desktop.iconUrl.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive);
}

QString DesktopIntegration::expectedIconPath(const AppSpec& app, const Paths& paths) {
    if (app.desktop.iconName.isEmpty()) {
        return {};
    }
    return isPngIcon(app) ? paths.pngIconPath(app.desktop.iconName)
                          : paths.scalableIconPath(app.desktop.iconName);
}

IntegrationStatus DesktopIntegration::checkStatus(const AppSpec& app, const Paths& paths) {
    IntegrationStatus st;
    if (app.kind != AppKind::DesktopApp || app.desktop.desktopFileName.isEmpty()) {
        st.applicable = false;
        return st;
    }

    st.applicable = true;
    st.desktopFilePath = paths.desktopFilePath(app.desktop.desktopFileName);
    st.desktopEntryExists = QFile::exists(st.desktopFilePath);

    if (st.desktopEntryExists) {
        QFile df(st.desktopFilePath);
        if (df.open(QIODevice::ReadOnly)) {
            const QString content = QString::fromUtf8(df.readAll());
            const QString execPath = QDir(paths.appInstallDir(app.installFolder)).filePath(app.binaryRelPath);
            const QString expectedPrefix = QStringLiteral("Exec=") + execPath;
            const QStringList lines = content.split(QLatin1Char('\n'));
            for (const QString& rawLine : lines) {
                const QString line = rawLine.trimmed();
                if (line == expectedPrefix || line.startsWith(expectedPrefix + QLatin1Char(' '))) {
                    st.desktopEntryValid = true;
                    break;
                }
            }
        }
    }

    if (!app.desktop.iconName.isEmpty()) {
        const QString expected = expectedIconPath(app, paths);
        const QString svgPath = paths.scalableIconPath(app.desktop.iconName);
        const QString pngPath = paths.pngIconPath(app.desktop.iconName);
        if (QFile::exists(expected)) {
            st.iconExists = true;
            st.iconFilePath = expected;
        } else if (QFile::exists(svgPath)) {
            st.iconExists = true;
            st.iconFilePath = svgPath;
        } else if (QFile::exists(pngPath)) {
            st.iconExists = true;
            st.iconFilePath = pngPath;
        } else {
            st.iconExists = false;
            st.iconFilePath = expected;
        }
    } else {
        st.iconExists = true;
    }

    return st;
}

QString DesktopIntegration::renderDesktopEntry(const AppSpec& app, const Paths& paths) {
    const QString execPath = QDir(paths.appInstallDir(app.installFolder)).filePath(app.binaryRelPath);
    QString execLine = execPath;
    if (!app.desktop.execArgs.isEmpty()) {
        execLine += QLatin1Char(' ') + app.desktop.execArgs;
    }

    QStringList lines;
    lines << QStringLiteral("[Desktop Entry]");
    lines << QStringLiteral("Name=%1").arg(app.desktop.name);
    if (!app.desktop.comment.isEmpty()) {
        lines << QStringLiteral("Comment=%1").arg(app.desktop.comment);
    }
    lines << QStringLiteral("Exec=%1").arg(execLine);
    lines << QStringLiteral("Terminal=false");
    if (app.desktop.singleMainWindow) {
        lines << QStringLiteral("SingleMainWindow=true");
    }
    lines << QStringLiteral("Type=Application");
    if (!app.desktop.iconName.isEmpty()) {
        lines << QStringLiteral("Icon=%1").arg(app.desktop.iconName);
    }
    if (!app.desktop.startupWMClass.isEmpty()) {
        lines << QStringLiteral("StartupWMClass=%1").arg(app.desktop.startupWMClass);
    }
    if (!app.desktop.mimeType.isEmpty()) {
        lines << QStringLiteral("MimeType=%1").arg(app.desktop.mimeType);
    }
    if (!app.desktop.categories.isEmpty()) {
        lines << QStringLiteral("Categories=%1").arg(app.desktop.categories);
    }
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

bool DesktopIntegration::installDesktopEntry(const AppSpec& app, const Paths& paths, QString* errorOut) {
    if (app.desktop.desktopFileName.isEmpty()) {
        return true;
    }
    if (!QDir().mkpath(paths.desktopDir)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to create desktop applications directory: %1").arg(paths.desktopDir);
        }
        return false;
    }

    const QString desktopPath = paths.desktopFilePath(app.desktop.desktopFileName);
    QSaveFile file(desktopPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to open '%1' for writing: %2").arg(desktopPath, file.errorString());
        }
        return false;
    }

    const QByteArray data = renderDesktopEntry(app, paths).toUtf8();
    if (file.write(data) != data.size() || !file.commit()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to write '%1': %2").arg(desktopPath, file.errorString());
        }
        return false;
    }
    return true;
}

bool DesktopIntegration::installIcon(const AppSpec& app,
                                     const Paths& paths,
                                     const QByteArray& iconBytes,
                                     QString* errorOut) {
    if (app.desktop.iconName.isEmpty() || iconBytes.isEmpty()) {
        return true;
    }

    const bool png = isPngIcon(app, iconBytes);
    const QString iconPath = png ? paths.pngIconPath(app.desktop.iconName)
                                 : paths.scalableIconPath(app.desktop.iconName);
    const QString otherPath = png ? paths.scalableIconPath(app.desktop.iconName)
                                  : paths.pngIconPath(app.desktop.iconName);

    const QString parentDir = QFileInfo(iconPath).absolutePath();
    if (!QDir().mkpath(parentDir)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to create icon directory: %1").arg(parentDir);
        }
        return false;
    }

    QSaveFile file(iconPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to open icon '%1': %2").arg(iconPath, file.errorString());
        }
        return false;
    }

    if (file.write(iconBytes) != iconBytes.size() || !file.commit()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to save icon '%1': %2").arg(iconPath, file.errorString());
        }
        return false;
    }

    if (otherPath != iconPath && QFile::exists(otherPath)) {
        QFile::remove(otherPath);
    }
    return true;
}

bool DesktopIntegration::removeIntegration(const AppSpec& app, const Paths& paths, QString* errorOut) {
    bool allOk = true;

    if (!app.desktop.desktopFileName.isEmpty()) {
        const QString desktopPath = paths.desktopFilePath(app.desktop.desktopFileName);
        if (QFile::exists(desktopPath) && !QFile::remove(desktopPath)) {
            if (errorOut) *errorOut = QStringLiteral("Failed to remove %1").arg(desktopPath);
            allOk = false;
        }
    }

    if (!app.desktop.iconName.isEmpty()) {
        const QStringList iconPaths = {
            paths.scalableIconPath(app.desktop.iconName),
            paths.pngIconPath(app.desktop.iconName),
        };
        for (const QString& iconPath : iconPaths) {
            if (QFile::exists(iconPath) && !QFile::remove(iconPath)) {
                if (errorOut) *errorOut = QStringLiteral("Failed to remove %1").arg(iconPath);
                allOk = false;
            }
        }
    }

    return allOk;
}

void DesktopIntegration::refreshDesktopCaches(const Paths& paths) {
    if (paths.isSandboxed) {
        return;
    }

    if (const QString bin = QStandardPaths::findExecutable(QStringLiteral("update-desktop-database"));
        !bin.isEmpty()) {
        QProcess::startDetached(bin, {paths.desktopDir});
    }
    if (const QString bin = QStandardPaths::findExecutable(QStringLiteral("gtk-update-icon-cache"));
        !bin.isEmpty()) {
        QProcess::startDetached(bin, {QStringLiteral("-f"), QStringLiteral("-t"), paths.iconsDir});
    }
    if (const QString bin = QStandardPaths::findExecutable(QStringLiteral("kbuildsycoca6"));
        !bin.isEmpty()) {
        QProcess::startDetached(bin, {});
    }
}

} // namespace tu
