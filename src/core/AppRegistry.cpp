#include "core/AppRegistry.h"

namespace tu {

const QVector<AppSpec>& AppRegistry::allApps() {
    static const QVector<AppSpec> apps = {
        AppSpec{
            .id = QStringLiteral("frog-tarball"),
            .displayName = QStringLiteral("Frog Tarball"),
            .summary = QStringLiteral("This application — manage tarball desktop apps and Steam Proton builds"),
            .githubRepo = QStringLiteral("williamloures/frog-tarball"),
            .kind = AppKind::DesktopApp,
            .isSelfApp = true,
            .installFolder = QStringLiteral("FrogTarball"),
            .compatToolName = QString(),
            .compatToolDisplayName = QString(),
            .binaryRelPath = QStringLiteral("frog-tarball"),
            .assetRegex = QStringLiteral(R"(^frog-tarball-[^/]+-linux-x86_64\.tar\.gz$)"),
            .stableTagRegex = QString(),
            .preReleaseTagRegex = QString(),
            .stripTopLevelDir = true,
            .trackPreReleases = true,
            .detector = VersionDetector::SelfApp,
            .desktop = DesktopSpec{
                .desktopFileName = QStringLiteral("frog-tarball.desktop"),
                .name = QStringLiteral("Frog Tarball"),
                .comment = QStringLiteral("Manage GitHub tarball desktop apps and Steam Proton builds"),
                .execArgs = QString(),
                .iconName = QStringLiteral("frog-tarball"),
                .iconUrl = QStringLiteral(
                    "https://raw.githubusercontent.com/williamloures/frog-tarball/main/assets/frog-tarball.svg"),
                .embeddedIconPath = QStringLiteral(":/icons/frog-tarball.svg"),
                .startupWMClass = QStringLiteral("frog-tarball"),
                .mimeType = QString(),
                .categories = QStringLiteral("System;Utility;PackageManager;"),
                .singleMainWindow = true,
            },
            .clean = CleanSpec{
                .configRelPaths = {QStringLiteral("frog-tarball")},
                .cacheRelPaths = {QStringLiteral("frog-tarball")},
                .stateRelPaths = {},
            },
        },
        AppSpec{
            .id = QStringLiteral("ferdium"),
            .displayName = QStringLiteral("Ferdium"),
            .summary = QStringLiteral("All your messaging and web services in one place"),
            .githubRepo = QStringLiteral("ferdium/ferdium-app"),
            .kind = AppKind::DesktopApp,
            .isSelfApp = false,
            .installFolder = QStringLiteral("Ferdium"),
            .compatToolName = QString(),
            .compatToolDisplayName = QString(),
            .binaryRelPath = QStringLiteral("ferdium"),
            // Verified against stable (Ferdium-linux-7.2.3.tar.gz) & pre-release (Ferdium-linux-7.2.4-nightly.3.tar.gz)
            .assetRegex = QStringLiteral(R"(^Ferdium-linux-[^/]+\.tar\.gz$)"),
            .stableTagRegex = QString(),
            .preReleaseTagRegex = QString(),
            .stripTopLevelDir = true,
            .trackPreReleases = true,
            .detector = VersionDetector::ElectronAsar,
            .desktop = DesktopSpec{
                .desktopFileName = QStringLiteral("ferdium.desktop"),
                .name = QStringLiteral("Ferdium"),
                .comment = QStringLiteral("All your services in one place"),
                .execArgs = QStringLiteral("%U"),
                .iconName = QStringLiteral("ferdium"),
                .iconUrl = QStringLiteral(
                    "https://raw.githubusercontent.com/ferdium/ferdium-app/develop/src/assets/images/logo.svg"),
                .embeddedIconPath = QString(),
                .startupWMClass = QStringLiteral("Ferdium"),
                .mimeType = QStringLiteral("x-scheme-handler/ferdium;"),
                .categories = QStringLiteral("Network;InstantMessaging;"),
                .singleMainWindow = false,
            },
            .clean = CleanSpec{
                .configRelPaths = {QStringLiteral("Ferdium")},
                .cacheRelPaths = {QStringLiteral("Ferdium"), QStringLiteral("ferdium")},
                .stateRelPaths = {},
            },
        },
        AppSpec{
            .id = QStringLiteral("heroic"),
            .displayName = QStringLiteral("Heroic Games Launcher"),
            .summary = QStringLiteral("Open source launcher for GOG, Epic Games and Amazon Games"),
            .githubRepo = QStringLiteral("Heroic-Games-Launcher/HeroicGamesLauncher"),
            .kind = AppKind::DesktopApp,
            .isSelfApp = false,
            .installFolder = QStringLiteral("Heroic"),
            .compatToolName = QString(),
            .compatToolDisplayName = QString(),
            .binaryRelPath = QStringLiteral("heroic"),
            // Verified against stable (Heroic-2.22.4-linux-x64.tar.xz) & pre-release (Heroic-3.0.0-beta.3-linux-x64.tar.xz)
            .assetRegex = QStringLiteral(R"(^Heroic-[^/]+-linux-x64\.tar\.xz$)"),
            .stableTagRegex = QString(),
            .preReleaseTagRegex = QString(),
            .stripTopLevelDir = true,
            .trackPreReleases = true,
            .detector = VersionDetector::ElectronAsar,
            .desktop = DesktopSpec{
                .desktopFileName = QStringLiteral("com.heroicgameslauncher.hgl.desktop"),
                .name = QStringLiteral("Heroic Games Launcher"),
                .comment = QStringLiteral("An Open Source Launcher for GOG, Epic Games and Amazon Games"),
                .execArgs = QStringLiteral("%u"),
                .iconName = QStringLiteral("com.heroicgameslauncher.hgl"),
                .iconUrl = QStringLiteral(
                    "https://raw.githubusercontent.com/Heroic-Games-Launcher/HeroicGamesLauncher/main/src/frontend/assets/heroic-icon.svg"),
                .embeddedIconPath = QString(),
                .startupWMClass = QStringLiteral("heroic"),
                .mimeType = QStringLiteral("x-scheme-handler/heroic;"),
                .categories = QStringLiteral("Game;"),
                .singleMainWindow = true,
            },
            .clean = CleanSpec{
                // Leaves user's downloaded games folder (e.g. ~/Games/Heroic) untouched!
                .configRelPaths = {QStringLiteral("heroic")},
                .cacheRelPaths = {QStringLiteral("heroic_gogdl")},
                .stateRelPaths = {QStringLiteral("Heroic")},
            },
        },
        AppSpec{
            .id = QStringLiteral("teams-for-linux"),
            .displayName = QStringLiteral("Teams for Linux"),
            .summary = QStringLiteral("Unofficial Microsoft Teams desktop client for Linux"),
            .githubRepo = QStringLiteral("IsmaelMartinez/teams-for-linux"),
            .kind = AppKind::DesktopApp,
            .isSelfApp = false,
            .installFolder = QStringLiteral("TeamsForLinux"),
            .compatToolName = QString(),
            .compatToolDisplayName = QString(),
            .binaryRelPath = QStringLiteral("teams-for-linux"),
            // Verified against teams-for-linux-2.35.0.tar.gz (explicitly excludes -arm64.tar.gz)
            .assetRegex = QStringLiteral(R"(^teams-for-linux-(?!.*-arm64\.tar\.gz$)[^/]+\.tar\.gz$)"),
            .stableTagRegex = QString(),
            .preReleaseTagRegex = QString(),
            .stripTopLevelDir = true,
            // Upstream occasionally flags plain semver tags (e.g. v2.33.0) as GitHub pre-releases;
            // rely strictly on /releases/latest so we never fall back to a plain-semver pre-release in Atom.
            .trackPreReleases = false,
            .useLatestRedirectForStable = true,
            .allowAtomStableFallback = false,
            .detector = VersionDetector::ElectronAsar,
            .desktop = DesktopSpec{
                .desktopFileName = QStringLiteral("teams-for-linux.desktop"),
                .name = QStringLiteral("Teams for Linux"),
                .comment = QStringLiteral("Unofficial client for Microsoft Teams for Linux"),
                .execArgs = QStringLiteral("%U"),
                .iconName = QStringLiteral("teams-for-linux"),
                .iconUrl = QStringLiteral(
                    "https://raw.githubusercontent.com/IsmaelMartinez/teams-for-linux/main/build/icons/256x256.png"),
                .embeddedIconPath = QString(),
                .startupWMClass = QStringLiteral("teams-for-linux"),
                .mimeType = QStringLiteral("x-scheme-handler/msteams;x-scheme-handler/web+msteams;"),
                .categories = QStringLiteral("Chat;Network;Office;"),
                .singleMainWindow = false,
            },
            .clean = CleanSpec{
                .configRelPaths = {QStringLiteral("teams-for-linux")},
                .cacheRelPaths = {QStringLiteral("teams-for-linux")},
                .stateRelPaths = {},
            },
        },
        AppSpec{
            .id = QStringLiteral("proton-ge"),
            .displayName = QStringLiteral("Proton-GE"),
            .summary = QStringLiteral("GloriousEggroll custom Steam Proton (compatibilitytools.d, x86_64)"),
            .githubRepo = QStringLiteral("GloriousEggroll/proton-ge-custom"),
            .kind = AppKind::SteamCompatTool,
            .isSelfApp = false,
            .installFolder = QStringLiteral("GE-Proton-Latest"),
            .compatToolName = QStringLiteral("GE-Proton-Latest"),
            .compatToolDisplayName = QStringLiteral("GE-Proton (Latest)"),
            .binaryRelPath = QStringLiteral("proton"),
            // Verified against GE-Proton11-19-x86_64.tar.gz
            .assetRegex = QStringLiteral(R"(^GE-Proton[^/]+-x86_64\.tar\.gz$)"),
            .stableTagRegex = QStringLiteral(R"(^GE-Proton\d+-\d+$)"),
            .preReleaseTagRegex = QString(),
            .stripTopLevelDir = true,
            .trackPreReleases = false,
            .detector = VersionDetector::ProtonVersionFile,
            .desktop = DesktopSpec{
                .desktopFileName = QString(),
                .name = QStringLiteral("Proton-GE"),
                .comment = QString(),
                .execArgs = QString(),
                .iconName = QStringLiteral("steam"),
                .iconUrl = QStringLiteral("https://github.com/GloriousEggroll.png?size=128"),
                .embeddedIconPath = QString(),
                .startupWMClass = QString(),
                .mimeType = QString(),
                .categories = QString(),
                .singleMainWindow = false,
            },
            .clean = CleanSpec{},
        },
        AppSpec{
            .id = QStringLiteral("proton-cachyos"),
            .displayName = QStringLiteral("Proton-CachyOS (x86_64-v3)"),
            .summary = QStringLiteral("CachyOS Steam Linux Runtime Proton optimized for x86_64-v3"),
            .githubRepo = QStringLiteral("CachyOS/proton-cachyos"),
            .kind = AppKind::SteamCompatTool,
            .isSelfApp = false,
            .installFolder = QStringLiteral("Proton-CachyOS-Latest-x86_64_v3"),
            .compatToolName = QStringLiteral("Proton-CachyOS-Latest-x86_64_v3"),
            .compatToolDisplayName = QStringLiteral("Proton-CachyOS Latest (x86_64-v3)"),
            .binaryRelPath = QStringLiteral("proton"),
            // Verified against SLR stable & nightly x86_64_v3 tarballs
            .assetRegex = QStringLiteral(R"(^proton-cachyos-[^/]+-x86_64_v3\.tar\.xz$)"),
            .stableTagRegex = QStringLiteral(R"(^cachyos-.*-slr$)"),
            .preReleaseTagRegex = QStringLiteral(R"(^cachyos-.*-nightly$)"),
            .stripTopLevelDir = true,
            .trackPreReleases = true,
            .detector = VersionDetector::ProtonVersionFile,
            .desktop = DesktopSpec{
                .desktopFileName = QString(),
                .name = QStringLiteral("Proton-CachyOS"),
                .comment = QString(),
                .execArgs = QString(),
                .iconName = QStringLiteral("steam"),
                .iconUrl = QStringLiteral("https://github.com/CachyOS.png?size=128"),
                .embeddedIconPath = QString(),
                .startupWMClass = QString(),
                .mimeType = QString(),
                .categories = QString(),
                .singleMainWindow = false,
            },
            .clean = CleanSpec{},
        },
    };
    return apps;
}

std::optional<AppSpec> AppRegistry::findById(const QString& idOrName) {
    const QString needle = idOrName.trimmed().toLower();
    for (const auto& app : allApps()) {
        if (app.id.toLower() == needle ||
            app.displayName.toLower() == needle ||
            (!app.installFolder.isEmpty() && app.installFolder.toLower() == needle)) {
            return app;
        }
    }
    return std::nullopt;
}

} // namespace tu
