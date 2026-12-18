#pragma once

#include "core/AppRegistry.h"
#include "core/Paths.h"

#include <QByteArray>
#include <QString>

namespace tu {

struct IntegrationStatus {
    bool applicable = false;          // True for DesktopApp with a desktop entry
    bool desktopEntryExists = false;
    bool desktopEntryValid = false;   // Exec= points to current installPath/binaryRelPath
    bool desktopEntryOutdated = false;// Managed metadata (Comment, Categories, etc.) differs from current template
    bool iconExists = false;
    bool iconOutdated = false;        // Wrong icon format (.svg vs .png) or outdated embedded SVG
    QString desktopFilePath;
    QString iconFilePath;

    bool isComplete() const {
        return !applicable || (desktopEntryExists && desktopEntryValid && iconExists);
    }

    bool isOutdated() const {
        return applicable && isComplete() && (desktopEntryOutdated || iconOutdated);
    }

    bool needsAttention() const {
        return applicable && (!isComplete() || desktopEntryOutdated || iconOutdated);
    }
};

class DesktopIntegration {
public:
    // Returns true if the app's icon is a PNG (based on magic header or URL extension).
    static bool isPngIcon(const AppSpec& app, const QByteArray& bytes = {});

    // Returns the expected installed icon path (.png in 256x256/apps or .svg in scalable/apps).
    static QString expectedIconPath(const AppSpec& app, const Paths& paths);

    // Inspects whether the .desktop entry (with matching Exec=) and icon are installed.
    static IntegrationStatus checkStatus(const AppSpec& app, const Paths& paths);

    // Generates the .desktop file text for the given app and install paths.
    static QString renderDesktopEntry(const AppSpec& app, const Paths& paths);

    // Writes the .desktop file atomically into paths.desktopDir.
    static bool installDesktopEntry(const AppSpec& app, const Paths& paths, QString* errorOut = nullptr);

    // Writes the SVG or PNG icon atomically into the appropriate hicolor theme directory.
    static bool installIcon(const AppSpec& app,
                            const Paths& paths,
                            const QByteArray& iconBytes,
                            QString* errorOut = nullptr);

    // Removes the app's .desktop file and installed SVG/PNG icon if present.
    static bool removeIntegration(const AppSpec& app, const Paths& paths, QString* errorOut = nullptr);

    // Best-effort refresh of desktop/KDE caches (no-op when paths.isSandboxed is true).
    static void refreshDesktopCaches(const Paths& paths);
};

} // namespace tu
