#include "core/Paths.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace tu {

namespace {

QString resolveXdgDir(QStandardPaths::StandardLocation loc, const QString& fallbackRelToHome) {
    const QString path = QStandardPaths::writableLocation(loc);
    if (!path.isEmpty() && QDir::isAbsolutePath(path)) {
        return QDir::cleanPath(path);
    }
    return QDir(QDir::homePath()).filePath(fallbackRelToHome);
}

QString resolveXdgStateHome() {
    // Qt 6.4-safe: QStandardPaths::StateLocation was added in Qt 6.7.
    const QString env = qEnvironmentVariable("XDG_STATE_HOME").trimmed();
    if (!env.isEmpty() && QDir::isAbsolutePath(env)) {
        return QDir::cleanPath(env);
    }
    return QDir(QDir::homePath()).filePath(QStringLiteral(".local/state"));
}

QSettings openSettings() {
    const QString iniPath = Paths::settingsFilePath();
    QDir().mkpath(QFileInfo(iniPath).absolutePath());
    return QSettings(iniPath, QSettings::IniFormat);
}

QString expandTilde(const QString& path) {
    const QString trimmed = path.trimmed();
    if (trimmed == QStringLiteral("~")) {
        return QDir::homePath();
    }
    if (trimmed.startsWith(QStringLiteral("~/"))) {
        return QDir(QDir::homePath()).filePath(trimmed.mid(2));
    }
    return trimmed;
}

} // namespace

QString Paths::settingsFilePath() {
    const QString configBase =
        resolveXdgDir(QStandardPaths::GenericConfigLocation, QStringLiteral(".config"));
    return QDir(configBase).filePath(QStringLiteral("frog-tarball/settings.ini"));
}

Paths Paths::systemDefault() {
    const QString home = QDir::homePath();
    const QString dataBase =
        resolveXdgDir(QStandardPaths::GenericDataLocation, QStringLiteral(".local/share"));
    Paths p;
    p.appsDir = QDir(home).filePath(QStringLiteral("apps"));
    p.desktopDir = QDir(dataBase).filePath(QStringLiteral("applications"));
    p.iconsDir = QDir(dataBase).filePath(QStringLiteral("icons/hicolor"));
    p.compatToolsDir = QDir(dataBase).filePath(QStringLiteral("Steam/compatibilitytools.d"));
    p.configBaseDir =
        resolveXdgDir(QStandardPaths::GenericConfigLocation, QStringLiteral(".config"));
    p.cacheBaseDir =
        resolveXdgDir(QStandardPaths::GenericCacheLocation, QStringLiteral(".cache"));
    p.stateBaseDir = resolveXdgStateHome();
    p.isSandboxed = false;
    return p;
}

Paths Paths::fromUserSettings() {
    Paths p = systemDefault();
    const QSettings settings = openSettings();

    const QString customApps = expandTilde(settings.value(QStringLiteral("paths/appsDir")).toString());
    if (!customApps.isEmpty()) {
        p.appsDir = QDir(customApps).absolutePath();
    }

    const QString customCompat = expandTilde(settings.value(QStringLiteral("paths/compatToolsDir")).toString());
    if (!customCompat.isEmpty()) {
        p.compatToolsDir = QDir(customCompat).absolutePath();
    }
    return p;
}

void Paths::saveUserSettings(const QString& appsDir, const QString& compatToolsDir) {
    QSettings settings = openSettings();
    const QString cleanApps = expandTilde(appsDir);
    const QString cleanCompat = expandTilde(compatToolsDir);

    if (cleanApps.isEmpty()) {
        settings.remove(QStringLiteral("paths/appsDir"));
    } else {
        settings.setValue(QStringLiteral("paths/appsDir"), QDir(cleanApps).absolutePath());
    }

    if (cleanCompat.isEmpty()) {
        settings.remove(QStringLiteral("paths/compatToolsDir"));
    } else {
        settings.setValue(QStringLiteral("paths/compatToolsDir"), QDir(cleanCompat).absolutePath());
    }
    settings.sync();
}

void Paths::resetUserSettings() {
    QSettings settings = openSettings();
    settings.remove(QStringLiteral("paths/appsDir"));
    settings.remove(QStringLiteral("paths/compatToolsDir"));
    settings.sync();
}

Paths Paths::fromRoot(const QString& rootDir) {
    const QString cleanRoot = QDir(rootDir).absolutePath();
    Paths p;
    p.appsDir = QDir(cleanRoot).filePath(QStringLiteral("apps"));
    p.desktopDir = QDir(cleanRoot).filePath(QStringLiteral("share/applications"));
    p.iconsDir = QDir(cleanRoot).filePath(QStringLiteral("share/icons/hicolor"));
    p.compatToolsDir = QDir(cleanRoot).filePath(QStringLiteral("share/Steam/compatibilitytools.d"));
    p.configBaseDir = QDir(cleanRoot).filePath(QStringLiteral("config"));
    p.cacheBaseDir = QDir(cleanRoot).filePath(QStringLiteral("cache"));
    p.stateBaseDir = QDir(cleanRoot).filePath(QStringLiteral("state"));
    p.isSandboxed = true;
    p.sandboxRoot = cleanRoot;
    return p;
}

QString Paths::appInstallDir(const QString& folderName) const {
    return QDir(appsDir).filePath(folderName);
}

QString Paths::compatToolInstallDir(const QString& folderName) const {
    return QDir(compatToolsDir).filePath(folderName);
}

QString Paths::desktopFilePath(const QString& desktopFileName) const {
    return QDir(desktopDir).filePath(desktopFileName);
}

QString Paths::scalableIconPath(const QString& iconName) const {
    return QDir(iconsDir).filePath(QStringLiteral("scalable/apps/%1.svg").arg(iconName));
}

QString Paths::pngIconPath(const QString& iconName, int size) const {
    return QDir(iconsDir).filePath(QStringLiteral("%1x%1/apps/%2.png").arg(size).arg(iconName));
}

QString Paths::cachedCardIconDir() const {
    return QDir(cacheBaseDir).filePath(QStringLiteral("frog-tarball/icons"));
}

} // namespace tu
