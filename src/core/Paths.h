#pragma once

#include <QString>

namespace tu {

struct Paths {
    QString appsDir;
    QString desktopDir;
    QString iconsDir;       // Base hicolor directory (e.g. ~/.local/share/icons/hicolor)
    QString compatToolsDir; // Steam compatibilitytools.d directory
    QString configBaseDir;  // ~/.config (or <root>/config in sandbox)
    QString cacheBaseDir;   // ~/.cache (or <root>/cache in sandbox)
    QString stateBaseDir;   // ~/.local/state (or <root>/state in sandbox)
    bool isSandboxed = false;
    QString sandboxRoot;

    // Default XDG/user paths without any QSettings overrides.
    static Paths systemDefault();

    // User paths with saved QSettings overrides applied (appsDir, compatToolsDir).
    static Paths fromUserSettings();

    // Saves custom user directories into frog-tarball's settings.ini (honoring XDG_CONFIG_HOME).
    static QString settingsFilePath();
    static void saveUserSettings(const QString& appsDir, const QString& compatToolsDir);
    static void resetUserSettings();

    // Isolated root paths under <root>/... (never touches real home dirs).
    static Paths fromRoot(const QString& rootDir);

    QString appInstallDir(const QString& folderName) const;
    QString compatToolInstallDir(const QString& folderName) const;
    QString desktopFilePath(const QString& desktopFileName) const;
    QString scalableIconPath(const QString& iconName) const;
    QString pngIconPath(const QString& iconName, int size = 256) const;
    QString cachedCardIconDir() const;
};

} // namespace tu
