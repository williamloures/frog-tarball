#pragma once

#include <QString>
#include <QStringList>
#include <QVector>
#include <optional>

namespace tu {

enum class AppKind {
    DesktopApp,      // Installed into <appsDir>/<installFolder>, with .desktop & icon integration
    SteamCompatTool  // Installed into <compatToolsDir>/<installFolder> with rolling compatibilitytool.vdf
};

enum class VersionDetector {
    ElectronAsar,
    ProtonVersionFile,
    SelfApp
};

struct DesktopSpec {
    QString desktopFileName;
    QString name;
    QString comment;
    QString execArgs;
    QString iconName;
    QString iconUrl;            // Official upstream icon URL (SVG/PNG) from the project's GitHub repo/org
    QString embeddedIconPath;   // Optional Qt resource path (e.g. ":/icons/frog-tarball.svg")
    QString startupWMClass;
    QString mimeType;
    QString categories;
    bool singleMainWindow = false;
};

struct CleanSpec {
    // Relative directories/files inside XDG config (~/.config), cache (~/.cache), and state (~/.local/state)
    QStringList configRelPaths;
    QStringList cacheRelPaths;
    QStringList stateRelPaths;
};

struct AppSpec {
    QString id;              // Internal ID, e.g. "frog-tarball", "ferdium", "heroic", "proton-ge", "proton-cachyos"
    QString displayName;     // UI title
    QString summary;         // Short description
    QString githubRepo;      // "owner/repo"
    AppKind kind = AppKind::DesktopApp;
    bool isSelfApp = false;

    // Fixed folder name under appsDir (DesktopApp) or compatToolsDir (SteamCompatTool).
    QString installFolder;

    // For SteamCompatTool: stable internal key and Steam UI display_name written into compatibilitytool.vdf
    // so Steam games bound to this tool automatically move to newer versions on update.
    QString compatToolName;
    QString compatToolDisplayName;

    QString binaryRelPath;   // Expected executable inside install dir
    QString assetRegex;      // Regex matching the Linux tarball asset filename

    // Optional release tag filters (used e.g. by Proton-CachyOS to select -slr and -nightly)
    QString stableTagRegex;
    QString preReleaseTagRegex;

    bool stripTopLevelDir = true;
    bool trackPreReleases = true;
    // Always resolve stable via /releases/latest (skips unreleased git tags & drafts in releases.atom).
    bool useLatestRedirectForStable = true;
    // Whether to fall back to releases.atom stable candidates if /releases/latest lacks a matching asset.
    // Disabled for repos whose GitHub pre-releases use plain semver tags (e.g. teams-for-linux).
    bool allowAtomStableFallback = true;
    // Run advisory `ldd` shared-library checks on installed DesktopApp ELF binaries (ignored for SteamCompatTool).
    bool checkSharedLibs = true;
    // Optional relative path to the ELF binary to inspect with `ldd` (defaults to binaryRelPath when empty).
    QString lddTargetRelPath = {};
    // Optional allowlist of library sonames to ignore if a curated app has known harmless `ldd` false positives.
    QStringList ignoredMissingLibs = {};
    VersionDetector detector = VersionDetector::ElectronAsar;
    DesktopSpec desktop;
    CleanSpec clean;
};

class AppRegistry {
public:
    static const QVector<AppSpec>& allApps();
    static std::optional<AppSpec> findById(const QString& idOrName);
};

} // namespace tu
