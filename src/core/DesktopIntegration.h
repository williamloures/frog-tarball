#pragma once

#include "core/AppRegistry.h"
#include "core/Paths.h"

#include <QByteArray>
#include <QString>

namespace tu {

class DesktopIntegration {
public:
    // Generates the .desktop file text for the given app and install paths.
    static QString renderDesktopEntry(const AppSpec& app, const Paths& paths);

    // Writes the .desktop file atomically into paths.desktopDir.
    static bool installDesktopEntry(const AppSpec& app, const Paths& paths, QString* errorOut = nullptr);

    // Writes the SVG icon atomically into paths.iconsDir/scalable/apps/<iconName>.svg.
    static bool installIcon(const AppSpec& app,
                            const Paths& paths,
                            const QByteArray& svgBytes,
                            QString* errorOut = nullptr);

    // Removes the app's .desktop file and scalable SVG icon if present.
    static bool removeIntegration(const AppSpec& app, const Paths& paths, QString* errorOut = nullptr);

    // Best-effort refresh of desktop/KDE caches (no-op when paths.isSandboxed is true).
    static void refreshDesktopCaches(const Paths& paths);
};

} // namespace tu
