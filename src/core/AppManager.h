#pragma once

#include "core/AppRegistry.h"
#include "core/ArchiveExtractor.h"
#include "core/DependencyChecker.h"
#include "core/DesktopIntegration.h"
#include "core/Paths.h"
#include "core/ReleaseFetcher.h"
#include "core/Version.h"

#include <QFuture>
#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <memory>
#include <optional>

namespace tu {

enum class TargetChannel {
    Stable,
    PreRelease
};

enum class SelfIntegrationState {
    Integrated,
    NotInstalled,
    RunningOtherCopy,
    LauncherMissing,
    LauncherOutdated,
};

struct AppState {
    AppSpec spec;

    // Local state
    bool installed = false;
    QString installedVersion;
    bool installedIsPreRelease = false;
    QString installedTag;
    QString installedAsset;
    QString installedSha256;
    QString installedAtIso;
    QString protonRawVersion;
    bool compatVdfValid = true;
    QString checkedElfRelPath;
    QString installPath;
    bool hasCleanableFiles = false;
    IntegrationStatus integration;
    bool depChecking = false;
    DependencyCheckResult depCheck;

    // Remote state
    bool checking = false;
    bool fetchError = false;
    QString fetchErrorMessage;
    std::optional<ReleaseInfo> latestStable;
    std::optional<ReleaseInfo> latestPreRelease;

    // Active operation state
    bool busy = false;
    QString operationStatus;
    int progressPercent = -1;
    QString lastError;

    // Derived capabilities & status helpers
    bool canInstallStable() const;
    bool canInstallPreRelease() const;
    bool hasUpdate() const;
    std::optional<ReleaseInfo> updateTarget() const;
    bool canMoveToPreRelease() const;
    bool canMoveToStable() const;
    bool canUninstall() const;
    bool canClean() const;
    bool hasDistinctCleanAction() const;
    bool canRecreateIntegration() const;
    bool canRepairCompatVdf() const;
    bool canCheckDependencies() const;
    bool canLaunch() const;
    bool preReleaseIsAheadOfStable() const;
    bool stableIsAheadOfInstalled() const;
    QString statusSummary() const;
};

class AppManager : public QObject {
    Q_OBJECT
public:
    explicit AppManager(const Paths& paths, QObject* parent = nullptr);
    ~AppManager() override;

    const Paths& paths() const { return m_paths; }
    void setPaths(const Paths& newPaths);

    const QVector<AppState>& states() const { return m_states; }
    const AppState* stateFor(const QString& appId) const;

    // Reloads local installation & cleanable status for all apps.
    void refreshLocalStates();

    // Checks GitHub releases for all apps (or one app) in parallel.
    void checkAll();
    void checkApp(const QString& appId);

    // Runs an asynchronous `ldd` shared-library check on an installed DesktopApp's ELF binary.
    void checkDependencies(const QString& appId, bool verboseLog = false);

    // Fetches & caches official project icons for all app cards.
    void fetchCardIcons();
    QString cachedIconPathFor(const QString& appId) const;

    // Downloads, verifies, extracts, atomically swaps, and integrates an app.
    void installOrSwitch(const QString& appId, TargetChannel channel);

    // Updates an already installed app along its current channel.
    void updateApp(const QString& appId);

    // Cancels an ongoing download/extraction for the given app (or all active operations).
    void cancelOperation(const QString& appId);
    void cancelAllOperations();

    // Clears a displayed operation error on appId.
    void clearLastError(const QString& appId);

    // Removes stale .<id>.download.<pid> / .<id>.staging.<pid> directories from dead PIDs.
    void pruneOrphanedStagingDirs();

    // Removes installed app/compat-tool directory (and desktop integration for DesktopApps),
    // leaving user config/cache/state data intact.
    void uninstallApp(const QString& appId);

    // Lists every currently existing path that Clean will remove for appId
    // (install dir(s), .desktop, icon, XDG config/cache/state dirs).
    QStringList collectCleanTargets(const QString& appId) const;

    // Full clean wipe of all targets returned by collectCleanTargets(appId).
    void cleanApp(const QString& appId);

    // Recreates .desktop entry + icon + desktop cache refresh for an installed DesktopApp.
    void recreateIntegration(const QString& appId);

    // Recreates desktop integration for all currently installed DesktopApps.
    void recreateAllIntegrations();

    // Re-patches compatibilitytool.vdf for an installed SteamCompatTool if missing or drifted.
    void repairCompatToolVdf(const QString& appId);

    // First-run self-integration helpers (checks if running binary is in <appsDir>/FrogTarball
    // and whether .desktop + icon are installed and pointing to the right path).
    SelfIntegrationState selfIntegrationState(QString* reasonOut = nullptr) const;
    bool needsSelfIntegration(QString* reasonOut = nullptr) const;
    bool installSelfFromRunningBinary(QString* installedBinPathOut = nullptr,
                                      QString* errorOut = nullptr);

    // Atomically replaces targetDir with stagingDir on the same filesystem,
    // rolling back from backupDir if the replacement fails.
    static bool swapDirectoriesAtomically(const QString& stagingDir,
                                          const QString& targetDir,
                                          QString* errorOut = nullptr);

    // Reads the version token from a Steam Proton 'version' file ("<timestamp> <version>").
    static std::optional<QString> readProtonVersionFile(const QString& compatDir);

    // Verifies whether compatibilitytool.vdf inside compatDir has the expected key & display_name.
    static bool checkCompatToolVdf(const QString& compatDir,
                                   const QString& internalName,
                                   const QString& displayName);

    // Patches compatibilitytool.vdf inside compatDir to use a stable internal key and display_name
    // so Steam games bound to this compatibility tool automatically use newer versions on update.
    static bool patchCompatToolVdf(const QString& compatDir,
                                   const QString& internalName,
                                   const QString& displayName,
                                   QString* errorOut = nullptr);

    // Checks /proc/cpuinfo for x86_64-v3 ISA flags (avx2, bmi1, bmi2, fma, movbe, f16c, sse4_2).
    static bool hostSupportsX86_64V3();

signals:
    void appStateChanged(const QString& appId);
    void operationProgressChanged(const QString& appId, int progressPercent, const QString& status);
    void iconCached(const QString& appId);
    void allChecksFinished();
    void operationFinished(const QString& appId, bool success, const QString& message);
    void manualDepCheckFinished(const QString& appId, bool ok, const QString& summary);
    void selfUpdateCompleted(const QString& newBinaryPath, const QString& newVersion);
    void logMessage(const QString& appId, const QString& message);

private:
    struct ActiveTask {
        QPointer<QNetworkReply> reply;
        std::shared_ptr<std::atomic<bool>> cancelFlag = std::make_shared<std::atomic<bool>>(false);
        QFuture<ExtractResult> extractFuture;
        QFuture<DependencyCheckResult> preflightDepFuture;
        QString tempDownloadDir;
        QString tempStagingDir;
    };

    AppState* mutableStateFor(const QString& appId);
    QString baseInstallParentDir(const AppSpec& spec) const;
    void refreshLocalState(AppState& st);
    void refreshDesktopAppLocalState(AppState& st);
    void refreshCompatToolLocalState(AppState& st);
    void cleanupTaskDirs(const ActiveTask& task);
    void finishOperation(const QString& appId,
                         bool success,
                         const QString& message,
                         bool runDepCheck = false);
    void startDownload(const QString& appId,
                       const ReleaseInfo& release,
                       TargetChannel channel,
                       const ReleaseAsset& asset);
    void startExtraction(const QString& appId,
                         const ReleaseInfo& release,
                         TargetChannel channel,
                         const ReleaseAsset& asset,
                         const QString& archivePath);
    void finalizeInstall(const QString& appId,
                         const ReleaseInfo& release,
                         TargetChannel channel,
                         const ReleaseAsset& asset,
                         const QString& stagingDir);
    void completeFinalizeInstall(const QString& appId,
                                 const ReleaseInfo& release,
                                 TargetChannel channel,
                                 const ReleaseAsset& asset,
                                 const QString& stagingDir);

    Paths m_paths;
    QNetworkAccessManager m_nam;
    ReleaseFetcher m_fetcher;
    QVector<AppState> m_states;
    QHash<QString, ActiveTask> m_activeTasks;
    QHash<QString, quint64> m_depCheckGen;
    QHash<QString, QFuture<DependencyCheckResult>> m_depCheckFutures;
    int m_pendingChecks = 0;
};

} // namespace tu
