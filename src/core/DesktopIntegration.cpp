#include "core/DesktopIntegration.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

namespace tu {

namespace {

bool hasPngMagic(const QByteArray& bytes) {
    static const QByteArray kPngSig("\x89PNG\r\n\x1a\n", 8);
    return bytes.size() >= kPngSig.size() && bytes.startsWith(kPngSig);
}

QHash<QString, QString> parseDesktopEntrySection(const QString& content) {
    QHash<QString, QString> map;
    bool inMainSection = false;
    const QStringList lines = content.split(QLatin1Char('\n'));
    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            if (inMainSection) {
                break;
            }
            inMainSection = (line == QStringLiteral("[Desktop Entry]"));
            continue;
        }
        if (!inMainSection) {
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq > 0) {
            map.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
        }
    }
    return map;
}

bool desktopMetadataDiffers(const QString& actualContent, const QString& expectedContent) {
    const QHash<QString, QString> actual = parseDesktopEntrySection(actualContent);
    const QHash<QString, QString> expected = parseDesktopEntrySection(expectedContent);

    // Compare managed metadata keys while deliberately ignoring Exec= so user-added
    // Wayland/env wrapper flags are preserved without false outdated warnings.
    static const QStringList managedKeys = {
        QStringLiteral("Name"),
        QStringLiteral("Comment"),
        QStringLiteral("Terminal"),
        QStringLiteral("Type"),
        QStringLiteral("Icon"),
        QStringLiteral("StartupWMClass"),
        QStringLiteral("MimeType"),
        QStringLiteral("Categories"),
        QStringLiteral("SingleMainWindow"),
    };
    for (const QString& key : managedKeys) {
        if (actual.value(key) != expected.value(key)) {
            return true;
        }
    }
    return false;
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
                if (!line.startsWith(QStringLiteral("Exec="))) {
                    continue;
                }
                if (line == expectedPrefix || line.startsWith(expectedPrefix + QLatin1Char(' '))) {
                    st.desktopEntryValid = true;
                    break;
                }
                // Also recognize user-customized env wrappers like: Exec=env VAR=1 /path/to/bin %U
                const QString cmd = line.mid(5).trimmed();
                if (cmd.startsWith(QStringLiteral("env ")) &&
                    (cmd.contains(QLatin1Char(' ') + execPath + QLatin1Char(' ')) ||
                     cmd.endsWith(QLatin1Char(' ') + execPath) ||
                     cmd.contains(QLatin1Char('"') + execPath + QLatin1Char('"')))) {
                    st.desktopEntryValid = true;
                    break;
                }
            }
            if (st.desktopEntryValid) {
                st.desktopEntryOutdated =
                    desktopMetadataDiffers(content, renderDesktopEntry(app, paths));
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
            // For embedded icons (e.g. Frog Tarball's bundled SVG), detect updated artwork
            if (!app.desktop.embeddedIconPath.isEmpty()) {
                QFile installedIcon(expected);
                QFile embeddedIcon(app.desktop.embeddedIconPath);
                if (installedIcon.open(QIODevice::ReadOnly) && embeddedIcon.open(QIODevice::ReadOnly)) {
                    st.iconOutdated = (installedIcon.readAll() != embeddedIcon.readAll());
                }
            }
        } else if (QFile::exists(svgPath)) {
            st.iconExists = true;
            st.iconFilePath = svgPath;
            st.iconOutdated = (expected != svgPath);
        } else if (QFile::exists(pngPath)) {
            st.iconExists = true;
            st.iconFilePath = pngPath;
            st.iconOutdated = (expected != pngPath);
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
