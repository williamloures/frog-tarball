#include "core/AppManager.h"

#include "core/AsarReader.h"
#include "core/DesktopIntegration.h"
#include "core/ProcessCheck.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>
#include <filesystem>
#include <unistd.h>

namespace tu {

namespace {

constexpr const char* kMetadataFileName = ".frog-tarball.json";
constexpr const char* kLegacyMetadataFileName = ".tarball-updater.json";

struct InstalledMetadata {
    QString tag;
    QString channel;
    QString asset;
    QString sha256;
    QString installedAt;
};

InstalledMetadata readMetadata(const QString& appDir) {
    InstalledMetadata meta;
    QFile f(QDir(appDir).filePath(QString::fromLatin1(kMetadataFileName)));
    if (!f.exists()) {
        f.setFileName(QDir(appDir).filePath(QString::fromLatin1(kLegacyMetadataFileName)));
    }
    if (!f.open(QIODevice::ReadOnly)) {
        return meta;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) {
        return meta;
    }
    const QJsonObject obj = doc.object();
    meta.tag = obj.value(QStringLiteral("tag")).toString();
    meta.channel = obj.value(QStringLiteral("channel")).toString();
    meta.asset = obj.value(QStringLiteral("asset")).toString();
    meta.sha256 = obj.value(QStringLiteral("sha256")).toString();
    meta.installedAt = obj.value(QStringLiteral("installedAt")).toString();
    return meta;
}

QString readMetadataTag(const QString& appDir, QString* channelOut = nullptr) {
    const InstalledMetadata meta = readMetadata(appDir);
    if (channelOut) {
        *channelOut = meta.channel;
    }
    return meta.tag;
}

bool writeMetadata(const QString& stagingDir,
                   const AppSpec& spec,
                   const QString& tag,
                   TargetChannel channel,
                   const QString& assetFileName,
                   const QString& sha256,
                   QString* errorOut) {
    QJsonObject obj;
    obj.insert(QStringLiteral("appId"), spec.id);
    obj.insert(QStringLiteral("tag"), tag);
    obj.insert(QStringLiteral("channel"),
               channel == TargetChannel::PreRelease ? QStringLiteral("prerelease")
                                                    : QStringLiteral("stable"));
    if (!assetFileName.isEmpty()) {
        obj.insert(QStringLiteral("asset"), assetFileName);
    }
    if (!sha256.isEmpty()) {
        obj.insert(QStringLiteral("sha256"), sha256);
    }
    obj.insert(QStringLiteral("installedAt"),
               QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    QSaveFile f(QDir(stagingDir).filePath(QString::fromLatin1(kMetadataFileName)));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = QStringLiteral("Failed writing metadata: %1").arg(f.errorString());
        return false;
    }
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    if (f.write(bytes) != bytes.size() || !f.commit()) {
        if (errorOut) *errorOut = QStringLiteral("Failed committing metadata: %1").arg(f.errorString());
        return false;
    }
    return true;
}

QNetworkRequest makeDownloadRequest(const QUrl& url) {
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("frog-tarball/" FROG_TARBALL_VERSION));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(60000);
    return req;
}

void removePathQuietly(const QString& path) {
    if (path.isEmpty()) {
        return;
    }
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::path(path.toStdString()), ec);
}

QString formatBytes(qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QStringLiteral("%1 KiB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MiB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}

bool looksLikeGitNightlySuffix(const QString& s) {
    static const QRegularExpression gitDescRe(QStringLiteral(R"(-\d+-g[0-9a-fA-F]{7,})"));
    return gitDescRe.match(s).hasMatch();
}

QString canonicalOrAbsolute(const QString& path) {
    std::error_code ec;
    const auto p = std::filesystem::weakly_canonical(std::filesystem::path(path.toStdString()), ec);
    if (!ec) {
        return QString::fromStdString(p.string());
    }
    return QFileInfo(path).absoluteFilePath();
}

} // namespace

// --- AppState derived helpers -----------------------------------------------

bool AppState::canInstallStable() const {
    return !installed && !busy && !checking && latestStable.has_value();
}

bool AppState::canInstallPreRelease() const {
    return !installed && !busy && !checking && spec.trackPreReleases && latestPreRelease.has_value();
}

std::optional<ReleaseInfo> AppState::updateTarget() const {
    if (!installed || installedVersion.isEmpty()) {
        return std::nullopt;
    }
    if (installedIsPreRelease) {
        if (latestPreRelease.has_value() &&
            Version::compare(installedVersion, latestPreRelease->tag) == VersionCompare::Older) {
            return latestPreRelease;
        }
        return std::nullopt;
    }
    if (latestStable.has_value() &&
        Version::compare(installedVersion, latestStable->tag) == VersionCompare::Older) {
        return latestStable;
    }
    return std::nullopt;
}

bool AppState::hasUpdate() const {
    return updateTarget().has_value();
}

bool AppState::canMoveToPreRelease() const {
    if (!installed || installedIsPreRelease || busy || checking ||
        !spec.trackPreReleases || !latestPreRelease.has_value()) {
        return false;
    }
    return Version::compare(installedVersion, latestPreRelease->tag) != VersionCompare::Same;
}

bool AppState::canMoveToStable() const {
    if (!installed || !installedIsPreRelease || busy || checking || !latestStable.has_value()) {
        return false;
    }
    return true;
}

bool AppState::canUninstall() const {
    return installed && !busy;
}

bool AppState::canClean() const {
    return hasCleanableFiles && !busy;
}

bool AppState::hasDistinctCleanAction() const {
    if (!canClean()) {
        return false;
    }
    if (!installed) {
        // Leftover files exist for an uninstalled app -> always show "Remove Leftover Data..."
        return true;
    }
    return !spec.clean.configRelPaths.isEmpty() ||
           !spec.clean.cacheRelPaths.isEmpty() ||
           !spec.clean.stateRelPaths.isEmpty();
}

bool AppState::canRecreateIntegration() const {
    return installed && !busy && spec.kind == AppKind::DesktopApp &&
           !spec.desktop.desktopFileName.isEmpty();
}

bool AppState::canRepairCompatVdf() const {
    return installed && !busy && spec.kind == AppKind::SteamCompatTool &&
           !spec.compatToolName.isEmpty() && !spec.compatToolDisplayName.isEmpty();
}

bool AppState::canCheckDependencies() const {
    return installed && !busy && !depChecking &&
           spec.kind == AppKind::DesktopApp && spec.checkSharedLibs;
}

bool AppState::canLaunch() const {
    return installed && !busy && spec.kind == AppKind::DesktopApp &&
           !spec.isSelfApp && !installPath.isEmpty();
}

bool AppState::preReleaseIsAheadOfStable() const {
    if (!latestPreRelease.has_value()) {
        return false;
    }
    if (!latestStable.has_value()) {
        return true;
    }
    const auto cmp = Version::compare(latestPreRelease->tag, latestStable->tag);
    if (cmp == VersionCompare::Newer) {
        return true;
    }
    if (cmp == VersionCompare::Unknown &&
        !latestPreRelease->isoUtc.isEmpty() && !latestStable->isoUtc.isEmpty()) {
        return latestPreRelease->isoUtc > latestStable->isoUtc;
    }
    return false;
}

bool AppState::stableIsAheadOfInstalled() const {
    if (!installed || !latestStable.has_value() || installedVersion.isEmpty()) {
        return false;
    }
    return Version::compare(installedVersion, latestStable->tag) == VersionCompare::Older;
}

QString AppState::statusSummary() const {
    if (busy) {
        return operationStatus.isEmpty() ? QStringLiteral("Working...") : operationStatus;
    }
    if (checking) {
        return QStringLiteral("Checking GitHub releases...");
    }
    if (fetchError) {
        return QStringLiteral("Check failed: %1").arg(fetchErrorMessage);
    }
    if (!installed) {
        return QStringLiteral("Not installed");
    }
    if (hasUpdate()) {
        const auto target = updateTarget();
        return installedIsPreRelease
                   ? QStringLiteral("Pre-release update available (%1)").arg(target->tag)
                   : QStringLiteral("Update available (%1)").arg(target->tag);
    }
    if (installedIsPreRelease && stableIsAheadOfInstalled()) {
        return QStringLiteral("Newer stable available (%1)").arg(latestStable->tag);
    }
    if (installedIsPreRelease) {
        return QStringLiteral("Up to date (pre-release)");
    }
    if (latestStable.has_value() &&
        Version::compare(installedVersion, latestStable->tag) == VersionCompare::Newer) {
        return QStringLiteral("Ahead of latest stable (local build)");
    }
    return QStringLiteral("Up to date");
}

// --- AppManager -------------------------------------------------------------

AppManager::AppManager(const Paths& paths, QObject* parent)
    : QObject(parent), m_paths(paths), m_fetcher(&m_nam, this) {
    pruneOrphanedStagingDirs();
    for (const auto& spec : AppRegistry::allApps()) {
        AppState st;
        st.spec = spec;
        refreshLocalState(st);
        m_states.push_back(std::move(st));
    }
}

AppManager::~AppManager() {
    // Snapshot tasks before aborting replies: QNetworkReply::abort() can synchronously emit
    // finished() -> finishOperation() -> m_activeTasks.remove(), which would invalidate iterators.
    const QList<QString> activeIds = m_activeTasks.keys();
    QVector<ActiveTask> tasksToClean;
    tasksToClean.reserve(activeIds.size());
    for (const QString& id : activeIds) {
        ActiveTask task = m_activeTasks.take(id);
        if (task.cancelFlag) {
            task.cancelFlag->store(true);
        }
        if (task.reply) {
            task.reply->disconnect(this);
            task.reply->abort();
        }
        tasksToClean.push_back(std::move(task));
    }
    for (auto& task : tasksToClean) {
        if (task.extractFuture.isRunning()) {
            task.extractFuture.waitForFinished();
        }
        if (task.preflightDepFuture.isRunning()) {
            task.preflightDepFuture.waitForFinished();
        }
        cleanupTaskDirs(task);
    }
    for (auto it = m_depCheckFutures.begin(); it != m_depCheckFutures.end(); ++it) {
        if (it->isRunning()) {
            it->waitForFinished();
        }
    }
}

void AppManager::setPaths(const Paths& newPaths) {
    m_paths = newPaths;
    pruneOrphanedStagingDirs();
    refreshLocalStates();
    for (const auto& st : m_states) {
        if (st.canCheckDependencies()) {
            checkDependencies(st.spec.id, false);
        }
    }
}

void AppManager::pruneOrphanedStagingDirs() {
    static const QRegularExpression kTempDirRe(
        QStringLiteral(R"(^\.([a-z0-9-]+)\.(download|staging)\.(\d+)$)"));

    const QStringList parentDirs = {m_paths.appsDir, m_paths.compatToolsDir};
    for (const QString& parentPath : parentDirs) {
        if (parentPath.isEmpty()) {
            continue;
        }
        const QDir dir(parentPath);
        if (!dir.exists()) {
            continue;
        }
        const QFileInfoList entries =
            dir.entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
        for (const QFileInfo& fi : entries) {
            const auto m = kTempDirRe.match(fi.fileName());
            if (!m.hasMatch()) {
                continue;
            }
            const qint64 pid = m.captured(3).toLongLong();
            if (pid <= 0 || pid == static_cast<qint64>(::getpid())) {
                continue;
            }
            if (!QFileInfo::exists(QStringLiteral("/proc/%1").arg(pid))) {
                removePathQuietly(fi.absoluteFilePath());
            }
        }
    }
}

bool AppManager::hostSupportsX86_64V3() {
    static const bool supported = []() {
        QFile f(QStringLiteral("/proc/cpuinfo"));
        if (!f.open(QIODevice::ReadOnly)) {
            return true; // Avoid false warnings if /proc/cpuinfo is unreadable
        }
        const QString text = QString::fromLatin1(f.readAll());
        const QStringList lines = text.split(QLatin1Char('\n'));
        for (const QString& line : lines) {
            if (!line.startsWith(QStringLiteral("flags")) &&
                !line.startsWith(QStringLiteral("Features"))) {
                continue;
            }
            const int colon = line.indexOf(QLatin1Char(':'));
            if (colon < 0) {
                continue;
            }
            const QStringList flags =
                line.mid(colon + 1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
            const QStringList required = {
                QStringLiteral("avx2"),
                QStringLiteral("bmi1"),
                QStringLiteral("bmi2"),
                QStringLiteral("fma"),
                QStringLiteral("movbe"),
                QStringLiteral("f16c"),
                QStringLiteral("sse4_2"),
            };
            for (const QString& req : required) {
                if (!flags.contains(req)) {
                    return false;
                }
            }
            return true;
        }
        return true;
    }();
    return supported;
}

bool AppManager::checkCompatToolVdf(const QString& compatDir,
                                    const QString& internalName,
                                    const QString& displayName) {
    if (compatDir.isEmpty() || internalName.isEmpty() || displayName.isEmpty()) {
        return false;
    }
    const QString vdfPath = QDir(compatDir).filePath(QStringLiteral("compatibilitytool.vdf"));
    QFile f(vdfPath);
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QString content = QString::fromUtf8(f.readAll());
    static const QRegularExpression keyRe(
        QStringLiteral(R"RE("compat_tools"\s*(?://[^\n]*\n\s*)*\{\s*(?://[^\n]*\n\s*)*"([^"]+)")RE"));
    static const QRegularExpression displayRe(
        QStringLiteral(R"RE("display_name"[ \t]+"([^"]+)")RE"));
    const auto keyMatch = keyRe.match(content);
    const auto displayMatch = displayRe.match(content);
    return keyMatch.hasMatch() && displayMatch.hasMatch() &&
           keyMatch.captured(1) == internalName &&
           displayMatch.captured(1) == displayName;
}

std::optional<QString> AppManager::readProtonVersionFile(const QString& compatDir) {
    QFile f(QDir(compatDir).filePath(QStringLiteral("version")));
    if (!f.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    const QString line = QString::fromUtf8(f.readLine()).trimmed();
    if (line.isEmpty()) {
        return std::nullopt;
    }
    const QStringList parts = line.split(QRegularExpression(QStringLiteral(R"(\s+)")), Qt::SkipEmptyParts);
    if (parts.size() >= 2) {
        return parts[1];
    }
    return parts[0];
}

bool AppManager::patchCompatToolVdf(const QString& compatDir,
                                    const QString& internalName,
                                    const QString& displayName,
                                    QString* errorOut) {
    if (internalName.isEmpty() || displayName.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid Steam compatibility tool metadata");
        return false;
    }

    const QString vdfPath = QDir(compatDir).filePath(QStringLiteral("compatibilitytool.vdf"));
    QString content;
    {
        QFile f(vdfPath);
        if (!f.open(QIODevice::ReadOnly)) {
            if (errorOut) {
                *errorOut = QStringLiteral("Failed opening compatibilitytool.vdf: %1").arg(f.errorString());
            }
            return false;
        }
        content = QString::fromUtf8(f.readAll());
    }

    // Patch the internal tool key inside "compat_tools" { "<KEY>" ... } and its "display_name",
    // preserving any additional upstream keys or comments. Fall back to a canonical Valve VDF
    // if the file layout is unexpected.
    static const QRegularExpression keyRe(
        QStringLiteral(R"RE("compat_tools"\s*(?://[^\n]*\n\s*)*\{\s*(?://[^\n]*\n\s*)*"([^"]+)")RE"));
    static const QRegularExpression displayRe(
        QStringLiteral(R"RE("display_name"[ \t]+"([^"]+)")RE"));

    QString updated = content;
    const auto keyMatch = keyRe.match(updated);
    bool patched = false;
    if (keyMatch.hasMatch()) {
        updated.replace(keyMatch.capturedStart(1), keyMatch.capturedLength(1), internalName);
        const auto displayMatch = displayRe.match(updated);
        if (displayMatch.hasMatch()) {
            updated.replace(displayMatch.capturedStart(1), displayMatch.capturedLength(1), displayName);
            patched = true;
        }
    }

    if (!patched) {
        updated = QStringLiteral(
                      "\"compatibilitytools\"\n"
                      "{\n"
                      "  \"compat_tools\"\n"
                      "  {\n"
                      "    \"%1\"\n"
                      "    {\n"
                      "      \"install_path\" \".\"\n"
                      "      \"display_name\" \"%2\"\n"
                      "      \"from_oslist\"  \"windows\"\n"
                      "      \"to_oslist\"    \"linux\"\n"
                      "    }\n"
                      "  }\n"
                      "}\n")
                      .arg(internalName, displayName);
    }

    QSaveFile out(vdfPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed writing compatibilitytool.vdf: %1").arg(out.errorString());
        }
        return false;
    }
    const QByteArray bytes = updated.toUtf8();
    if (out.write(bytes) != bytes.size() || !out.commit()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed committing compatibilitytool.vdf: %1").arg(out.errorString());
        }
        return false;
    }
    return true;
}

const AppState* AppManager::stateFor(const QString& appId) const {
    for (const auto& st : m_states) {
        if (st.spec.id == appId) {
            return &st;
        }
    }
    return nullptr;
}

AppState* AppManager::mutableStateFor(const QString& appId) {
    for (auto& st : m_states) {
        if (st.spec.id == appId) {
            return &st;
        }
    }
    return nullptr;
}

QString AppManager::baseInstallParentDir(const AppSpec& spec) const {
    return (spec.kind == AppKind::SteamCompatTool) ? m_paths.compatToolsDir : m_paths.appsDir;
}

void AppManager::refreshLocalState(AppState& st) {
    if (st.spec.kind == AppKind::SteamCompatTool) {
        refreshCompatToolLocalState(st);
    } else {
        refreshDesktopAppLocalState(st);
    }
    st.hasCleanableFiles = !collectCleanTargets(st.spec.id).isEmpty();
}

void AppManager::refreshDesktopAppLocalState(AppState& st) {
    st.installPath = m_paths.appInstallDir(st.spec.installFolder);
    st.integration = DesktopIntegration::checkStatus(st.spec, m_paths);
    st.checkedElfRelPath =
        st.spec.lddTargetRelPath.isEmpty() ? st.spec.binaryRelPath : st.spec.lddTargetRelPath;
    st.protonRawVersion.clear();
    st.compatVdfValid = true;
    const QDir dir(st.installPath);
    if (!dir.exists()) {
        st.installed = false;
        st.installedVersion.clear();
        st.installedIsPreRelease = false;
        st.installedTag.clear();
        st.installedAsset.clear();
        st.installedSha256.clear();
        st.installedAtIso.clear();
        st.depChecking = false;
        st.depCheck = DependencyCheckResult{};
        ++m_depCheckGen[st.spec.id];
        return;
    }

    const InstalledMetadata meta = readMetadata(st.installPath);
    const QString& metaTag = meta.tag;
    const QString& metaChannel = meta.channel;

    std::optional<QString> detectedVer;
    if (st.spec.detector == VersionDetector::ElectronAsar) {
        detectedVer = AsarReader::readVersion(st.installPath);
    } else if (st.spec.detector == VersionDetector::SelfApp) {
        if (!metaTag.isEmpty()) {
            detectedVer = Version::normalize(metaTag);
        } else {
            // If running directly from this install directory, trust compiled-in version
            const QString expectedBin = canonicalOrAbsolute(dir.filePath(st.spec.binaryRelPath));
            const QString runningBin = canonicalOrAbsolute(QCoreApplication::applicationFilePath());
            if (expectedBin == runningBin) {
                detectedVer = QStringLiteral(FROG_TARBALL_VERSION);
            }
        }
    }

    if (!detectedVer.has_value() && !metaTag.isEmpty()) {
        detectedVer = Version::normalize(metaTag);
    }

    const QString binPath = dir.filePath(st.spec.binaryRelPath);
    st.installed = detectedVer.has_value() || QFileInfo::exists(binPath);
    if (!st.installed) {
        st.depChecking = false;
        st.depCheck = DependencyCheckResult{};
        ++m_depCheckGen[st.spec.id];
    }
    st.installedVersion = detectedVer.value_or(QString());
    st.installedTag = metaTag;
    st.installedAsset = meta.asset;
    st.installedSha256 = meta.sha256;
    st.installedAtIso = meta.installedAt;

    if (!st.installedVersion.isEmpty()) {
        st.installedIsPreRelease = Version::isPreReleaseTag(st.installedVersion);
    } else if (!metaTag.isEmpty()) {
        st.installedIsPreRelease = Version::isPreReleaseTag(metaTag);
    } else {
        st.installedIsPreRelease = (metaChannel == QStringLiteral("prerelease"));
    }
}

void AppManager::refreshCompatToolLocalState(AppState& st) {
    st.installed = false;
    st.installedVersion.clear();
    st.installedIsPreRelease = false;
    st.installedTag.clear();
    st.installedAsset.clear();
    st.installedSha256.clear();
    st.installedAtIso.clear();
    st.protonRawVersion.clear();
    st.compatVdfValid = true;
    st.checkedElfRelPath.clear();
    st.installPath = m_paths.compatToolInstallDir(st.spec.installFolder);
    st.integration = IntegrationStatus{};

    if (st.spec.installFolder.isEmpty()) {
        return;
    }

    const QDir dir(st.installPath);
    if (!dir.exists() || !QFileInfo::exists(dir.filePath(st.spec.binaryRelPath))) {
        return;
    }

    const InstalledMetadata meta = readMetadata(st.installPath);
    const QString& metaTag = meta.tag;
    const QString& metaChannel = meta.channel;
    const auto verFile = readProtonVersionFile(st.installPath);

    st.installed = true;
    st.installedTag = metaTag;
    st.installedAsset = meta.asset;
    st.installedSha256 = meta.sha256;
    st.installedAtIso = meta.installedAt;
    st.protonRawVersion = verFile.value_or(QString());
    st.compatVdfValid = checkCompatToolVdf(st.installPath,
                                           st.spec.compatToolName,
                                           st.spec.compatToolDisplayName);

    if (!metaTag.isEmpty()) {
        st.installedVersion = metaTag;
        st.installedIsPreRelease = (metaChannel == QStringLiteral("prerelease")) ||
                                   Version::isPreReleaseTag(metaTag);
    } else if (verFile.has_value()) {
        st.installedVersion = *verFile;
        st.installedIsPreRelease = Version::isPreReleaseTag(*verFile) || looksLikeGitNightlySuffix(*verFile);
    } else {
        st.installedVersion = st.spec.installFolder;
        st.installedIsPreRelease = false;
    }
}

void AppManager::refreshLocalStates() {
    for (auto& st : m_states) {
        refreshLocalState(st);
        emit appStateChanged(st.spec.id);
    }
}

QString AppManager::cachedIconPathFor(const QString& appId) const {
    const AppState* st = stateFor(appId);
    if (!st) {
        return {};
    }
    if (!st->spec.desktop.embeddedIconPath.isEmpty()) {
        return st->spec.desktop.embeddedIconPath;
    }

    const QDir cacheDir(m_paths.cachedCardIconDir());
    for (const QString& ext : {QStringLiteral("svg"), QStringLiteral("png")}) {
        const QString p = cacheDir.filePath(QStringLiteral("%1.%2").arg(appId, ext));
        if (QFile::exists(p)) {
            return p;
        }
    }
    return {};
}

void AppManager::fetchCardIcons() {
    const QString cacheDirPath = m_paths.cachedCardIconDir();
    QDir().mkpath(cacheDirPath);

    for (const auto& st : m_states) {
        if (!st.spec.desktop.embeddedIconPath.isEmpty() || st.spec.desktop.iconUrl.isEmpty()) {
            continue;
        }
        const QString appId = st.spec.id;
        if (!cachedIconPathFor(appId).isEmpty()) {
            continue;
        }

        const QUrl url(st.spec.desktop.iconUrl);
        const bool isSvg = st.spec.desktop.iconUrl.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive);
        const QString destPath = QDir(cacheDirPath)
                                     .filePath(QStringLiteral("%1.%2").arg(appId, isSvg ? QStringLiteral("svg")
                                                                                        : QStringLiteral("png")));

        QNetworkReply* reply = m_nam.get(makeDownloadRequest(url));
        connect(reply, &QNetworkReply::finished, this, [this, reply, appId, destPath]() {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError) {
                return;
            }
            const QByteArray data = reply->readAll();
            if (data.isEmpty()) {
                return;
            }
            QDir().mkpath(QFileInfo(destPath).absolutePath());
            QSaveFile f(destPath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
                f.write(data) == data.size() &&
                f.commit()) {
                emit iconCached(appId);
            }
        });
    }
}

void AppManager::checkAll() {
    for (const auto& st : m_states) {
        checkApp(st.spec.id);
    }
}

void AppManager::checkApp(const QString& appId) {
    AppState* st = mutableStateFor(appId);
    if (!st || st->checking || st->busy) {
        return;
    }

    refreshLocalState(*st);
    if (st->canCheckDependencies()) {
        checkDependencies(appId, false);
    }
    st->checking = true;
    st->fetchError = false;
    st->fetchErrorMessage.clear();
    ++m_pendingChecks;
    emit appStateChanged(appId);

    const QString repo = st->spec.githubRepo;
    const TagFilter filter{
        st->spec.stableTagRegex,
        st->spec.preReleaseTagRegex,
        st->spec.assetRegex,
        st->spec.trackPreReleases,
        st->spec.useLatestRedirectForStable,
        st->spec.allowAtomStableFallback,
    };

    m_fetcher.fetchRepoReleases(repo, filter, [this, appId](RepoReleases res) {
        AppState* s = mutableStateFor(appId);
        if (s) {
            s->checking = false;
            if (!res.error.isEmpty()) {
                s->fetchError = true;
                s->fetchErrorMessage = res.error;
                emit logMessage(appId,
                                QStringLiteral("Warning: release check failed for %1: %2")
                                    .arg(s->spec.displayName, res.error));
            } else {
                s->fetchError = false;
                s->fetchErrorMessage.clear();
                s->lastError.clear();
                s->latestStable = res.stable;
                s->latestPreRelease = s->spec.trackPreReleases ? res.preRelease : std::nullopt;
            }
            emit appStateChanged(appId);
        }

        --m_pendingChecks;
        if (m_pendingChecks <= 0) {
            m_pendingChecks = 0;
            emit allChecksFinished();
        }
    });
}

void AppManager::checkDependencies(const QString& appId, bool verboseLog) {
    AppState* st = mutableStateFor(appId);
    if (!st || !st->installed || st->spec.kind != AppKind::DesktopApp || !st->spec.checkSharedLibs) {
        return;
    }

    const QString installDir = st->installPath;
    const QString relTarget = st->spec.lddTargetRelPath.isEmpty() ? st->spec.binaryRelPath
                                                                  : st->spec.lddTargetRelPath;
    const QString binPath = QDir(installDir).filePath(relTarget);
    const QStringList ignoredLibs = st->spec.ignoredMissingLibs;

    const quint64 gen = ++m_depCheckGen[appId];
    st->depChecking = true;
    emit appStateChanged(appId);

    auto* watcher = new QFutureWatcher<DependencyCheckResult>(this);
    connect(watcher, &QFutureWatcher<DependencyCheckResult>::finished, this,
            [this, watcher, appId, gen, verboseLog, binPath]() {
                const DependencyCheckResult res = watcher->result();
                watcher->deleteLater();

                if (m_depCheckGen.value(appId) != gen) {
                    return;
                }
                m_depCheckFutures.remove(appId);

                AppState* s = mutableStateFor(appId);
                if (!s || !s->installed) {
                    return;
                }

                s->depChecking = false;
                s->depCheck = res;
                emit appStateChanged(appId);

                if (!res.error.isEmpty()) {
                    emit logMessage(appId,
                                    QStringLiteral("Warning: dependency check failed for %1 (%2): %3")
                                        .arg(s->spec.displayName, binPath, res.error));
                    if (verboseLog) {
                        emit manualDepCheckFinished(
                            appId, false,
                            QStringLiteral("%1: dependency check failed — %2")
                                .arg(s->spec.displayName, res.error));
                    }
                } else if (res.hasIssues()) {
                    emit logMessage(appId,
                                    QStringLiteral("Warning: missing shared libraries for %1 (%2): %3")
                                        .arg(s->spec.displayName, binPath, res.summaryText()));
                    if (verboseLog) {
                        emit manualDepCheckFinished(
                            appId, false,
                            QStringLiteral("%1: missing shared libraries (%2)")
                                .arg(s->spec.displayName, res.summaryText()));
                    }
                } else if (verboseLog) {
                    if (!res.lddAvailable) {
                        emit logMessage(appId, QStringLiteral("Dependency check skipped: 'ldd' not found in PATH"));
                        emit manualDepCheckFinished(
                            appId, false,
                            QStringLiteral("%1: dependency check unavailable ('ldd' not found in PATH)")
                                .arg(s->spec.displayName));
                    } else if (res.skippedNotElf) {
                        emit logMessage(appId,
                                        QStringLiteral("Dependency check skipped (%1 is not an ELF executable)")
                                            .arg(binPath));
                        emit manualDepCheckFinished(
                            appId, true,
                            QStringLiteral("%1: skipped (launcher script)").arg(s->spec.displayName));
                    } else {
                        emit logMessage(appId,
                                        QStringLiteral("Dependency check OK for %1 (%2) — all shared libraries found")
                                            .arg(s->spec.displayName, binPath));
                        emit manualDepCheckFinished(
                            appId, true,
                            QStringLiteral("%1: all shared libraries OK").arg(s->spec.displayName));
                    }
                }
            });

    QFuture<DependencyCheckResult> fut = QtConcurrent::run([binPath, installDir, ignoredLibs]() {
        return DependencyChecker::checkBinary(binPath, installDir, ignoredLibs);
    });
    m_depCheckFutures.insert(appId, fut);
    watcher->setFuture(fut);
}

void AppManager::updateApp(const QString& appId) {
    const AppState* st = stateFor(appId);
    if (!st) {
        return;
    }
    if (!st->installed) {
        emit operationFinished(appId, false, QStringLiteral("App is not installed"));
        return;
    }
    const TargetChannel ch =
        st->installedIsPreRelease ? TargetChannel::PreRelease : TargetChannel::Stable;
    installOrSwitch(appId, ch);
}

void AppManager::installOrSwitch(const QString& appId, TargetChannel channel) {
    AppState* st = mutableStateFor(appId);
    if (!st) {
        emit operationFinished(appId, false, QStringLiteral("Unknown app: %1").arg(appId));
        return;
    }
    if (st->busy) {
        return;
    }

    const auto& releaseOpt =
        (channel == TargetChannel::PreRelease) ? st->latestPreRelease : st->latestStable;
    if (!releaseOpt.has_value()) {
        emit operationFinished(appId, false, QStringLiteral("No release available for selected channel"));
        return;
    }

    // Refuse to replace files while the target application is running (skip own PID for self-update)
    if (st->installed && !st->installPath.isEmpty()) {
        const auto running = ProcessCheck::findRunningInDir(st->installPath, st->spec.isSelfApp);
        if (!running.isEmpty()) {
            const QString msg =
                QStringLiteral("%1 is still running (PID %2) — check the system tray or quit it completely before updating.")
                    .arg(st->spec.displayName)
                    .arg(running.first().pid);
            st->lastError = msg;
            emit appStateChanged(appId);
            emit operationFinished(appId, false, msg);
            return;
        }
    }

    const ReleaseInfo release = *releaseOpt;
    st->busy = true;
    st->lastError.clear();
    st->progressPercent = -1;
    st->operationStatus = QStringLiteral("Finding download for %1...").arg(release.tag);

    ActiveTask task;
    m_activeTasks.insert(appId, task);
    emit appStateChanged(appId);
    emit logMessage(appId, st->operationStatus);

    const QString repo = st->spec.githubRepo;
    const QString regexStr = st->spec.assetRegex;

    m_fetcher.fetchReleaseAssets(repo, release.tag, [this, appId, release, channel, regexStr](AssetsResult res) {
        if (!m_activeTasks.contains(appId) || m_activeTasks[appId].cancelFlag->load()) {
            finishOperation(appId, false, QStringLiteral("Cancelled"));
            return;
        }
        if (!res.error.isEmpty()) {
            finishOperation(appId, false, res.error);
            return;
        }

        const QRegularExpression re(regexStr);
        std::optional<ReleaseAsset> matched;
        for (const auto& asset : res.assets) {
            if (re.match(asset.fileName).hasMatch()) {
                matched = asset;
                break;
            }
        }

        if (!matched.has_value()) {
            finishOperation(appId, false,
                            QStringLiteral("No matching Linux tarball asset found for %1").arg(release.tag));
            return;
        }

        startDownload(appId, release, channel, *matched);
    });
}

void AppManager::startDownload(const QString& appId,
                               const ReleaseInfo& release,
                               TargetChannel channel,
                               const ReleaseAsset& asset) {
    AppState* st = mutableStateFor(appId);
    if (!st || !m_activeTasks.contains(appId)) {
        return;
    }

    const QString parentDir = baseInstallParentDir(st->spec);
    if (!QDir().mkpath(parentDir)) {
        finishOperation(appId, false,
                        QStringLiteral("Failed to create target directory: %1").arg(parentDir));
        return;
    }

    // Advisory free-space check before downloading large archives
    const QStorageInfo storage(parentDir);
    if (storage.isValid() && storage.bytesAvailable() > 0) {
        const qint64 minFreeBytes =
            (st->spec.kind == AppKind::SteamCompatTool) ? (512LL * 1024 * 1024) : (64LL * 1024 * 1024);
        if (storage.bytesAvailable() < minFreeBytes) {
            emit logMessage(appId,
                            QStringLiteral("Warning: low disk space in %1 (%2 available)")
                                .arg(parentDir, formatBytes(storage.bytesAvailable())));
        }
    }

    const qint64 pid = static_cast<qint64>(::getpid());
    const QString dlDir = QDir(parentDir)
                              .filePath(QStringLiteral(".%1.download.%2").arg(st->spec.id).arg(pid));
    removePathQuietly(dlDir);
    if (!QDir().mkpath(dlDir)) {
        finishOperation(appId, false, QStringLiteral("Failed to create download temp directory"));
        return;
    }

    const QString archivePath = QDir(dlDir).filePath(asset.fileName);
    auto outFile = std::make_shared<QFile>(archivePath);
    if (!outFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        removePathQuietly(dlDir);
        finishOperation(appId, false,
                        QStringLiteral("Failed to create '%1': %2").arg(archivePath, outFile->errorString()));
        return;
    }

    auto hasher = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
    auto writeFailed = std::make_shared<bool>(false);

    st->operationStatus = QStringLiteral("Downloading %1...").arg(asset.fileName);
    st->progressPercent = 0;
    emit appStateChanged(appId);
    emit logMessage(appId, QStringLiteral("Downloading %1").arg(asset.downloadUrl));

    QNetworkReply* reply = m_nam.get(makeDownloadRequest(QUrl(asset.downloadUrl)));
    m_activeTasks[appId].tempDownloadDir = dlDir;
    m_activeTasks[appId].reply = reply;

    connect(reply, &QNetworkReply::readyRead, this, [reply, outFile, hasher, writeFailed]() {
        if (*writeFailed) {
            return;
        }
        const QByteArray chunk = reply->readAll();
        if (chunk.isEmpty()) {
            return;
        }
        hasher->addData(chunk);
        if (outFile->write(chunk) != chunk.size()) {
            *writeFailed = true;
            reply->abort();
        }
    });

    auto throttleTimer = std::make_shared<QElapsedTimer>();
    throttleTimer->start();
    auto lastPct = std::make_shared<int>(-2);

    connect(reply, &QNetworkReply::downloadProgress, this,
            [this, appId, fileName = asset.fileName, throttleTimer, lastPct](qint64 received, qint64 total) {
                AppState* s = mutableStateFor(appId);
                if (!s || !s->busy) {
                    return;
                }
                int pct = -1;
                if (total > 0) {
                    pct = static_cast<int>((received * 100) / total);
                    s->progressPercent = pct;
                    s->operationStatus = QStringLiteral("Downloading %1 (%2 / %3)")
                                             .arg(fileName, formatBytes(received), formatBytes(total));
                } else {
                    s->progressPercent = -1;
                    s->operationStatus =
                        QStringLiteral("Downloading %1 (%2)").arg(fileName, formatBytes(received));
                }
                const bool done = (total > 0 && received >= total);
                const bool pctChanged = (pct != *lastPct);
                if (done || throttleTimer->elapsed() >= 80 || (pctChanged && throttleTimer->elapsed() >= 40)) {
                    throttleTimer->restart();
                    *lastPct = pct;
                    emit operationProgressChanged(appId, s->progressPercent, s->operationStatus);
                }
            });

    connect(reply, &QNetworkReply::finished, this,
            [this, appId, release, channel, asset, archivePath, reply, outFile, hasher, writeFailed]() {
                reply->deleteLater();

                if (!*writeFailed && reply->bytesAvailable() > 0) {
                    const QByteArray rest = reply->readAll();
                    hasher->addData(rest);
                    if (outFile->write(rest) != rest.size()) {
                        *writeFailed = true;
                    }
                }
                outFile->flush();
                outFile->close();

                if (!m_activeTasks.contains(appId) || m_activeTasks[appId].cancelFlag->load()) {
                    finishOperation(appId, false, QStringLiteral("Download cancelled"));
                    return;
                }
                m_activeTasks[appId].reply = nullptr;

                if (*writeFailed) {
                    finishOperation(appId, false,
                                    QStringLiteral("Disk write failed: %1").arg(outFile->errorString()));
                    return;
                }

                if (reply->error() != QNetworkReply::NoError) {
                    finishOperation(appId, false,
                                    QStringLiteral("Download failed: %1").arg(reply->errorString()));
                    return;
                }

                if (!asset.sha256.isEmpty()) {
                    const QString actualSha = QString::fromLatin1(hasher->result().toHex()).toLower();
                    if (actualSha != asset.sha256) {
                        emit logMessage(appId,
                                        QStringLiteral("Error: SHA-256 mismatch — expected %1, got %2")
                                            .arg(asset.sha256, actualSha));
                        finishOperation(
                            appId, false,
                            QStringLiteral("Download integrity check failed and was safely discarded "
                                           "(SHA-256 mismatch: expected %1..., got %2...). Please try again.")
                                .arg(asset.sha256.left(12), actualSha.left(12)));
                        return;
                    }
                    emit logMessage(appId, QStringLiteral("SHA-256 verified (%1)").arg(actualSha));
                } else {
                    emit logMessage(appId,
                                    QStringLiteral("Note: upstream release did not publish a SHA-256 digest."));
                }

                startExtraction(appId, release, channel, asset, archivePath);
            });
}

void AppManager::startExtraction(const QString& appId,
                                 const ReleaseInfo& release,
                                 TargetChannel channel,
                                 const ReleaseAsset& asset,
                                 const QString& archivePath) {
    AppState* st = mutableStateFor(appId);
    if (!st || !m_activeTasks.contains(appId)) {
        return;
    }

    const QString parentDir = baseInstallParentDir(st->spec);
    const qint64 pid = static_cast<qint64>(::getpid());
    const QString stagingDir = QDir(parentDir)
                                   .filePath(QStringLiteral(".%1.staging.%2").arg(st->spec.id).arg(pid));
    removePathQuietly(stagingDir);
    m_activeTasks[appId].tempStagingDir = stagingDir;

    st->operationStatus = QStringLiteral("Extracting %1...").arg(asset.fileName);
    st->progressPercent = -1;
    emit appStateChanged(appId);
    emit logMessage(appId, st->operationStatus);

    const auto cancelFlag = m_activeTasks[appId].cancelFlag;

    auto* watcher = new QFutureWatcher<ExtractResult>(this);
    connect(watcher, &QFutureWatcher<ExtractResult>::finished, this,
            [this, watcher, appId, release, channel, asset, stagingDir]() {
                const ExtractResult res = watcher->result();
                watcher->deleteLater();

                if (!m_activeTasks.contains(appId) || m_activeTasks[appId].cancelFlag->load()) {
                    finishOperation(appId, false, QStringLiteral("Extraction cancelled"));
                    return;
                }
                if (!res.ok) {
                    finishOperation(appId, false, res.error);
                    return;
                }

                emit logMessage(appId, QStringLiteral("Extracted %1 entries (top-level '%2')")
                                           .arg(res.entriesExtracted)
                                           .arg(res.strippedPrefix));
                finalizeInstall(appId, release, channel, asset, stagingDir);
            });

    QFuture<ExtractResult> fut = QtConcurrent::run([archivePath, stagingDir, cancelFlag]() {
        return ArchiveExtractor::extract(archivePath, stagingDir, true, cancelFlag.get());
    });
    m_activeTasks[appId].extractFuture = fut;
    watcher->setFuture(fut);
}

bool AppManager::swapDirectoriesAtomically(const QString& stagingDir,
                                           const QString& targetDir,
                                           QString* errorOut) {
    namespace fs = std::filesystem;
    const fs::path staging(stagingDir.toStdString());
    const fs::path target(targetDir.toStdString());
    const fs::path backup = target.parent_path() / ("." + target.filename().string() + ".backup");

    std::error_code ec;
    const bool hadExisting = fs::exists(target, ec);
    if (ec) {
        if (errorOut) *errorOut = QStringLiteral("Failed checking target directory: %1").arg(QString::fromStdString(ec.message()));
        return false;
    }

    if (hadExisting) {
        if (fs::exists(backup, ec)) {
            fs::remove_all(backup, ec);
        }
        fs::rename(target, backup, ec);
        if (ec) {
            if (errorOut) {
                *errorOut = QStringLiteral("Failed moving existing install to backup: %1")
                                .arg(QString::fromStdString(ec.message()));
            }
            return false;
        }
    }

    fs::rename(staging, target, ec);
    if (ec) {
        const QString swapErr = QStringLiteral("Failed moving staged install into place: %1")
                                    .arg(QString::fromStdString(ec.message()));
        if (hadExisting) {
            std::error_code rbEc;
            fs::rename(backup, target, rbEc);
            if (rbEc && errorOut) {
                *errorOut = swapErr + QStringLiteral(" (rollback also failed: %1)")
                                          .arg(QString::fromStdString(rbEc.message()));
                return false;
            }
        }
        if (errorOut) *errorOut = swapErr;
        return false;
    }

    if (hadExisting) {
        fs::remove_all(backup, ec);
    }
    return true;
}

void AppManager::finalizeInstall(const QString& appId,
                                 const ReleaseInfo& release,
                                 TargetChannel channel,
                                 const ReleaseAsset& asset,
                                 const QString& stagingDir) {
    AppState* st = mutableStateFor(appId);
    if (!st) {
        return;
    }

    const QFileInfo binInfo(QDir(stagingDir).filePath(st->spec.binaryRelPath));
    if (!binInfo.exists() || !binInfo.isFile()) {
        finishOperation(appId, false,
                        QStringLiteral("Extracted archive is missing expected binary '%1'")
                            .arg(st->spec.binaryRelPath));
        return;
    }
    if (!binInfo.isExecutable()) {
        QFile::setPermissions(binInfo.absoluteFilePath(),
                              binInfo.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup |
                                  QFileDevice::ExeOther);
    }

    if (st->spec.detector == VersionDetector::ElectronAsar) {
        QString asarErr;
        if (!AsarReader::readVersion(stagingDir, &asarErr).has_value()) {
            finishOperation(appId, false,
                            QStringLiteral("Staged app verification failed: %1").arg(asarErr));
            return;
        }
    } else if (st->spec.kind == AppKind::SteamCompatTool) {
        if (!QFile::exists(QDir(stagingDir).filePath(QStringLiteral("compatibilitytool.vdf"))) ||
            !QFile::exists(QDir(stagingDir).filePath(QStringLiteral("toolmanifest.vdf")))) {
            finishOperation(
                appId, false,
                QStringLiteral("This Proton archive is missing its Steam setup files "
                               "(compatibilitytool.vdf / toolmanifest.vdf). Your existing install was not changed."));
            return;
        }
        QString vdfErr;
        if (!patchCompatToolVdf(stagingDir, st->spec.compatToolName, st->spec.compatToolDisplayName,
                                &vdfErr)) {
            finishOperation(appId, false, vdfErr);
            return;
        }
    }

    if (st->spec.isSelfApp && st->spec.checkSharedLibs) {
        const QString relTarget = st->spec.lddTargetRelPath.isEmpty() ? st->spec.binaryRelPath
                                                                      : st->spec.lddTargetRelPath;
        const QString stagedBin = QDir(stagingDir).filePath(relTarget);
        const QStringList ignoredLibs = st->spec.ignoredMissingLibs;

        st->operationStatus = QStringLiteral("Verifying system libraries...");
        st->progressPercent = -1;
        emit operationProgressChanged(appId, st->progressPercent, st->operationStatus);

        auto* watcher = new QFutureWatcher<DependencyCheckResult>(this);
        connect(watcher, &QFutureWatcher<DependencyCheckResult>::finished, this,
                [this, watcher, appId, release, channel, asset, stagingDir]() {
                    const DependencyCheckResult stagedDeps = watcher->result();
                    watcher->deleteLater();

                    if (!m_activeTasks.contains(appId) || m_activeTasks[appId].cancelFlag->load()) {
                        finishOperation(appId, false, QStringLiteral("Cancelled"));
                        return;
                    }
                    AppState* s = mutableStateFor(appId);
                    if (!s) {
                        return;
                    }
                    if (stagedDeps.checked && stagedDeps.hasIssues()) {
                        finishOperation(
                            appId, false,
                            QStringLiteral("Skipped updating %1 — the new build needs %2, which isn't installed here. "
                                           "Install it with your package manager and try again.")
                                .arg(s->spec.displayName, stagedDeps.summaryText()));
                        return;
                    }
                    completeFinalizeInstall(appId, release, channel, asset, stagingDir);
                });

        QFuture<DependencyCheckResult> fut = QtConcurrent::run([stagedBin, stagingDir, ignoredLibs]() {
            return DependencyChecker::checkBinary(stagedBin, stagingDir, ignoredLibs);
        });
        if (m_activeTasks.contains(appId)) {
            m_activeTasks[appId].preflightDepFuture = fut;
        }
        watcher->setFuture(fut);
        return;
    }

    completeFinalizeInstall(appId, release, channel, asset, stagingDir);
}

void AppManager::completeFinalizeInstall(const QString& appId,
                                         const ReleaseInfo& release,
                                         TargetChannel channel,
                                         const ReleaseAsset& asset,
                                         const QString& stagingDir) {
    AppState* st = mutableStateFor(appId);
    if (!st) {
        return;
    }

    QString metaErr;
    if (!writeMetadata(stagingDir, st->spec, release.tag, channel, asset.fileName, asset.sha256, &metaErr)) {
        finishOperation(appId, false, metaErr);
        return;
    }

    const QString targetPath = (st->spec.kind == AppKind::SteamCompatTool)
                                   ? m_paths.compatToolInstallDir(st->spec.installFolder)
                                   : m_paths.appInstallDir(st->spec.installFolder);

    const auto running = ProcessCheck::findRunningInDir(targetPath, st->spec.isSelfApp);
    if (!running.isEmpty()) {
        finishOperation(
            appId, false,
            QStringLiteral("%1 was started during download (PID %2) — check the system tray or quit it completely and try again.")
                .arg(st->spec.displayName)
                .arg(running.first().pid));
        return;
    }

    st->operationStatus = QStringLiteral("Installing %1...").arg(release.tag);
    emit appStateChanged(appId);

    const bool isSelf = st->spec.isSelfApp;
    const QString newBinPath = QDir(targetPath).filePath(st->spec.binaryRelPath);

    QString swapErr;
    if (!swapDirectoriesAtomically(stagingDir, targetPath, &swapErr)) {
        finishOperation(appId, false, swapErr);
        return;
    }
    if (m_activeTasks.contains(appId)) {
        m_activeTasks[appId].tempStagingDir.clear();
    }

    if (st->spec.kind == AppKind::SteamCompatTool) {
        finishOperation(appId, true,
                        QStringLiteral("Installed %1 %2 into %3 (restart Steam to apply)")
                            .arg(st->spec.displayName, release.tag, st->spec.installFolder));
        return;
    }

    // DesktopApp integration (.desktop + SVG icon)
    QString desktopErr;
    if (!DesktopIntegration::installDesktopEntry(st->spec, m_paths, &desktopErr)) {
        finishOperation(appId, false,
                        QStringLiteral("App installed, but desktop entry failed: %1").arg(desktopErr));
        return;
    }

    // For Frog Tarball itself, prefer the SVG bundled inside the new tarball or embedded resource
    if (isSelf) {
        QByteArray svgBytes;
        QFile bundledSvg(QDir(targetPath).filePath(QStringLiteral("frog-tarball.svg")));
        if (bundledSvg.open(QIODevice::ReadOnly)) {
            svgBytes = bundledSvg.readAll();
        } else {
            QFile resSvg(st->spec.desktop.embeddedIconPath);
            if (resSvg.open(QIODevice::ReadOnly)) {
                svgBytes = resSvg.readAll();
            }
        }
        if (!svgBytes.isEmpty()) {
            DesktopIntegration::installIcon(st->spec, m_paths, svgBytes);
        }
        DesktopIntegration::refreshDesktopCaches(m_paths);
        finishOperation(appId, true,
                        QStringLiteral("Installed %1 %2").arg(st->spec.displayName, release.tag),
                        true);
        emit selfUpdateCompleted(newBinPath, release.tag);
        return;
    }

    const QString iconUrl = st->spec.desktop.iconUrl;
    if (!iconUrl.isEmpty()) {
        st->operationStatus = QStringLiteral("Integrating desktop icon...");
        emit appStateChanged(appId);

        QNetworkReply* iconReply = m_nam.get(makeDownloadRequest(QUrl(iconUrl)));
        if (m_activeTasks.contains(appId)) {
            m_activeTasks[appId].reply = iconReply;
        }

        connect(iconReply, &QNetworkReply::finished, this, [this, appId, release, iconReply]() {
            iconReply->deleteLater();
            if (m_activeTasks.contains(appId)) {
                m_activeTasks[appId].reply = nullptr;
            }
            AppState* s = mutableStateFor(appId);
            if (!s) {
                return;
            }
            QByteArray iconBytes;
            if (iconReply->error() == QNetworkReply::NoError) {
                iconBytes = iconReply->readAll();
            } else {
                emit logMessage(appId,
                                QStringLiteral("Warning: could not download icon: %1")
                                    .arg(iconReply->errorString()));
                const QString cached = cachedIconPathFor(appId);
                if (!cached.isEmpty()) {
                    QFile cf(cached);
                    if (cf.open(QIODevice::ReadOnly)) {
                        iconBytes = cf.readAll();
                    }
                }
            }
            if (!iconBytes.isEmpty()) {
                QString iconErr;
                if (!DesktopIntegration::installIcon(s->spec, m_paths, iconBytes, &iconErr)) {
                    emit logMessage(appId, QStringLiteral("Warning: icon install failed: %1").arg(iconErr));
                }
            }

            DesktopIntegration::refreshDesktopCaches(m_paths);
            finishOperation(appId, true,
                            QStringLiteral("Installed %1 %2").arg(s->spec.displayName, release.tag),
                            true);
        });
        return;
    }

    DesktopIntegration::refreshDesktopCaches(m_paths);
    finishOperation(appId, true,
                    QStringLiteral("Installed %1 %2").arg(st->spec.displayName, release.tag),
                    true);
}

void AppManager::cancelOperation(const QString& appId) {
    if (!m_activeTasks.contains(appId)) {
        return;
    }
    auto& task = m_activeTasks[appId];
    if (task.cancelFlag) {
        task.cancelFlag->store(true);
    }
    if (task.reply) {
        task.reply->abort();
    }
}

void AppManager::cancelAllOperations() {
    const QList<QString> ids = m_activeTasks.keys();
    for (const QString& id : ids) {
        cancelOperation(id);
    }
}

void AppManager::clearLastError(const QString& appId) {
    if (AppState* st = mutableStateFor(appId)) {
        if (!st->lastError.isEmpty() || st->fetchError) {
            st->lastError.clear();
            st->fetchError = false;
            st->fetchErrorMessage.clear();
            emit appStateChanged(appId);
        }
    }
}

void AppManager::uninstallApp(const QString& appId) {
    AppState* st = mutableStateFor(appId);
    if (!st || st->busy) {
        return;
    }
    if (!st->installed) {
        emit operationFinished(appId, false, QStringLiteral("App is not installed"));
        return;
    }

    const QString targetPath = st->installPath;
    const auto running = ProcessCheck::findRunningInDir(targetPath, st->spec.isSelfApp);
    if (!running.isEmpty()) {
        const QString msg =
            QStringLiteral("%1 is still running (PID %2) — check the system tray or quit it completely before uninstalling.")
                .arg(st->spec.displayName)
                .arg(running.first().pid);
        st->lastError = msg;
        emit appStateChanged(appId);
        emit operationFinished(appId, false, msg);
        return;
    }

    st->busy = true;
    st->operationStatus = QStringLiteral("Uninstalling...");
    emit appStateChanged(appId);

    {
        std::error_code ec;
        std::filesystem::remove_all(std::filesystem::path(targetPath.toStdString()), ec);
        if (ec) {
            finishOperation(appId, false,
                            QStringLiteral("Failed to remove '%1': %2")
                                .arg(targetPath, QString::fromStdString(ec.message())));
            return;
        }
    }

    if (st->spec.kind == AppKind::DesktopApp) {
        QString desktopErr;
        DesktopIntegration::removeIntegration(st->spec, m_paths, &desktopErr);
        DesktopIntegration::refreshDesktopCaches(m_paths);
    }

    finishOperation(appId, true, QStringLiteral("Uninstalled %1").arg(st->spec.displayName));
}

QStringList AppManager::collectCleanTargets(const QString& appId) const {
    const AppState* st = stateFor(appId);
    if (!st) {
        return {};
    }

    QStringList targets;
    auto addIfExists = [&targets](const QString& path) {
        if (!path.isEmpty() && QFileInfo::exists(path) && !targets.contains(path)) {
            targets.push_back(path);
        }
    };

    if (st->spec.kind == AppKind::SteamCompatTool) {
        addIfExists(m_paths.compatToolInstallDir(st->spec.installFolder));
    } else {
        addIfExists(m_paths.appInstallDir(st->spec.installFolder));
        if (!st->spec.desktop.desktopFileName.isEmpty()) {
            addIfExists(m_paths.desktopFilePath(st->spec.desktop.desktopFileName));
        }
        if (!st->spec.desktop.iconName.isEmpty()) {
            addIfExists(m_paths.scalableIconPath(st->spec.desktop.iconName));
            addIfExists(m_paths.pngIconPath(st->spec.desktop.iconName));
        }
    }

    for (const QString& rel : st->spec.clean.configRelPaths) {
        addIfExists(QDir(m_paths.configBaseDir).filePath(rel));
    }
    for (const QString& rel : st->spec.clean.cacheRelPaths) {
        addIfExists(QDir(m_paths.cacheBaseDir).filePath(rel));
    }
    for (const QString& rel : st->spec.clean.stateRelPaths) {
        addIfExists(QDir(m_paths.stateBaseDir).filePath(rel));
    }

    return targets;
}

void AppManager::cleanApp(const QString& appId) {
    AppState* st = mutableStateFor(appId);
    if (!st || st->busy) {
        return;
    }

    const QStringList targets = collectCleanTargets(appId);
    if (targets.isEmpty()) {
        emit operationFinished(appId, true,
                               QStringLiteral("Nothing to clean for %1").arg(st->spec.displayName));
        return;
    }

    const QString procDir = (st->spec.kind == AppKind::SteamCompatTool)
                                ? m_paths.compatToolInstallDir(st->spec.installFolder)
                                : m_paths.appInstallDir(st->spec.installFolder);
    const auto running = ProcessCheck::findRunningInDir(procDir, st->spec.isSelfApp);
    if (!running.isEmpty()) {
        const QString msg =
            QStringLiteral("%1 is still running (PID %2) — check the system tray or quit it completely before removing its files.")
                .arg(st->spec.displayName)
                .arg(running.first().pid);
        st->lastError = msg;
        emit appStateChanged(appId);
        emit operationFinished(appId, false, msg);
        return;
    }

    st->busy = true;
    st->operationStatus = QStringLiteral("Removing app and data...");
    emit appStateChanged(appId);

    for (const QString& path : targets) {
        std::error_code ec;
        std::filesystem::remove_all(std::filesystem::path(path.toStdString()), ec);
        if (ec) {
            finishOperation(appId, false,
                            QStringLiteral("Failed to remove '%1': %2")
                                .arg(path, QString::fromStdString(ec.message())));
            return;
        }
    }

    if (st->spec.kind == AppKind::DesktopApp) {
        DesktopIntegration::refreshDesktopCaches(m_paths);
    }

    const QString itemWord = (targets.size() == 1) ? QStringLiteral("1 item removed")
                                                   : QStringLiteral("%1 items removed").arg(targets.size());
    finishOperation(appId, true,
                    QStringLiteral("Removed %1 (%2)").arg(st->spec.displayName, itemWord));
}

void AppManager::recreateIntegration(const QString& appId) {
    AppState* st = mutableStateFor(appId);
    if (!st || st->busy) {
        return;
    }
    if (st->spec.kind != AppKind::DesktopApp || st->spec.desktop.desktopFileName.isEmpty()) {
        emit operationFinished(appId, false,
                               QStringLiteral("%1 does not use desktop integration").arg(st->spec.displayName));
        return;
    }
    if (!st->installed) {
        emit operationFinished(appId, false,
                               QStringLiteral("%1 is not installed").arg(st->spec.displayName));
        return;
    }

    st->busy = true;
    st->lastError.clear();
    st->progressPercent = -1;
    st->operationStatus = QStringLiteral("Repairing app launcher...");
    ActiveTask task;
    m_activeTasks.insert(appId, task);
    emit appStateChanged(appId);

    QString desktopErr;
    if (!DesktopIntegration::installDesktopEntry(st->spec, m_paths, &desktopErr)) {
        finishOperation(appId, false,
                        QStringLiteral("Failed to write app launcher: %1").arg(desktopErr));
        return;
    }

    // 1. Self app: prefer embedded resource from the running binary, fallback to bundled SVG on disk
    if (st->spec.isSelfApp) {
        QByteArray svgBytes;
        QFile resSvg(st->spec.desktop.embeddedIconPath);
        if (resSvg.open(QIODevice::ReadOnly)) {
            svgBytes = resSvg.readAll();
        } else {
            QFile bundledSvg(QDir(st->installPath).filePath(QStringLiteral("frog-tarball.svg")));
            if (bundledSvg.open(QIODevice::ReadOnly)) {
                svgBytes = bundledSvg.readAll();
            }
        }
        QString iconErr;
        if (!svgBytes.isEmpty() && !DesktopIntegration::installIcon(st->spec, m_paths, svgBytes, &iconErr)) {
            finishOperation(appId, false, QStringLiteral("App launcher created, but icon failed: %1").arg(iconErr));
            return;
        }
        DesktopIntegration::refreshDesktopCaches(m_paths);
        finishOperation(appId, true,
                        QStringLiteral("Repaired app launcher for %1").arg(st->spec.displayName));
        return;
    }

    // 2. Try cached icon first (instant, works offline)
    const QString cachedIcon = cachedIconPathFor(appId);
    if (!cachedIcon.isEmpty()) {
        QFile f(cachedIcon);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray bytes = f.readAll();
            if (!bytes.isEmpty()) {
                QString iconErr;
                if (!DesktopIntegration::installIcon(st->spec, m_paths, bytes, &iconErr)) {
                    finishOperation(appId, false,
                                    QStringLiteral("App launcher created, but icon failed: %1").arg(iconErr));
                    return;
                }
                DesktopIntegration::refreshDesktopCaches(m_paths);
                finishOperation(appId, true,
                                QStringLiteral("Repaired app launcher for %1").arg(st->spec.displayName));
                return;
            }
        }
    }

    // 3. Download icon from upstream iconUrl if not cached
    const QString iconUrl = st->spec.desktop.iconUrl;
    if (!iconUrl.isEmpty()) {
        st->operationStatus = QStringLiteral("Downloading launcher icon...");
        emit appStateChanged(appId);

        QNetworkReply* iconReply = m_nam.get(makeDownloadRequest(QUrl(iconUrl)));
        m_activeTasks[appId].reply = iconReply;

        connect(iconReply, &QNetworkReply::finished, this, [this, appId, iconReply]() {
            iconReply->deleteLater();
            if (m_activeTasks.contains(appId)) {
                m_activeTasks[appId].reply = nullptr;
            }
            AppState* s = mutableStateFor(appId);
            if (!s) {
                return;
            }
            if (!m_activeTasks.contains(appId) || m_activeTasks[appId].cancelFlag->load()) {
                finishOperation(appId, false, QStringLiteral("Cancelled"));
                return;
            }

            bool iconOk = false;
            QString iconFailure;
            if (iconReply->error() == QNetworkReply::NoError) {
                const QByteArray bytes = iconReply->readAll();
                if (!bytes.isEmpty()) {
                    // Cache card icon as well
                    const QString ext = DesktopIntegration::isPngIcon(s->spec, bytes)
                                            ? QStringLiteral("png")
                                            : QStringLiteral("svg");
                    const QString cacheDest =
                        QDir(m_paths.cachedCardIconDir()).filePath(QStringLiteral("%1.%2").arg(appId, ext));
                    QDir().mkpath(QFileInfo(cacheDest).absolutePath());
                    QSaveFile cf(cacheDest);
                    if (cf.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
                        cf.write(bytes) == bytes.size() && cf.commit()) {
                        emit iconCached(appId);
                    }

                    QString iconErr;
                    if (DesktopIntegration::installIcon(s->spec, m_paths, bytes, &iconErr)) {
                        iconOk = true;
                    } else {
                        iconFailure = QStringLiteral("icon install failed: %1").arg(iconErr);
                        emit logMessage(appId, QStringLiteral("Warning: %1").arg(iconFailure));
                    }
                } else {
                    iconFailure = QStringLiteral("empty icon response");
                }
            } else {
                iconFailure = QStringLiteral("could not download icon: %1").arg(iconReply->errorString());
                emit logMessage(appId, QStringLiteral("Warning: %1").arg(iconFailure));
            }

            DesktopIntegration::refreshDesktopCaches(m_paths);
            if (!iconOk && !DesktopIntegration::checkStatus(s->spec, m_paths).iconExists) {
                finishOperation(appId, false,
                                QStringLiteral("App launcher created, but %1").arg(iconFailure));
                return;
            }
            finishOperation(appId, true,
                            QStringLiteral("Repaired app launcher for %1").arg(s->spec.displayName));
        });
        return;
    }

    DesktopIntegration::refreshDesktopCaches(m_paths);
    finishOperation(appId, true,
                    QStringLiteral("Repaired app launcher for %1").arg(st->spec.displayName));
}

void AppManager::recreateAllIntegrations() {
    for (const auto& st : m_states) {
        if (st.canRecreateIntegration()) {
            recreateIntegration(st.spec.id);
        }
    }
}

void AppManager::repairCompatToolVdf(const QString& appId) {
    AppState* st = mutableStateFor(appId);
    if (!st || !st->canRepairCompatVdf()) {
        return;
    }
    QString err;
    if (!patchCompatToolVdf(st->installPath,
                            st->spec.compatToolName,
                            st->spec.compatToolDisplayName,
                            &err)) {
        st->lastError = err;
        emit appStateChanged(appId);
        emit logMessage(appId, QStringLiteral("Error: %1").arg(err));
        emit operationFinished(appId, false, err);
        return;
    }
    refreshLocalState(*st);
    st->lastError.clear();
    emit appStateChanged(appId);
    const QString msg =
        QStringLiteral("Repaired Steam tool entry for %1 (restart Steam to apply)").arg(st->spec.displayName);
    emit logMessage(appId, msg);
    emit operationFinished(appId, true, msg);
}

SelfIntegrationState AppManager::selfIntegrationState(QString* reasonOut) const {
    const auto selfSpec = AppRegistry::findById(QStringLiteral("frog-tarball"));
    if (!selfSpec.has_value()) {
        return SelfIntegrationState::Integrated;
    }

    const QString expectedDir = m_paths.appInstallDir(selfSpec->installFolder);
    const QString expectedBin = canonicalOrAbsolute(QDir(expectedDir).filePath(selfSpec->binaryRelPath));
    const QString runningBin = canonicalOrAbsolute(QCoreApplication::applicationFilePath());

    if (!QFileInfo::exists(expectedBin)) {
        if (reasonOut) {
            *reasonOut = QStringLiteral("Frog Tarball isn't installed in %1 yet.").arg(expectedDir);
        }
        return SelfIntegrationState::NotInstalled;
    }

    if (runningBin != expectedBin) {
        if (reasonOut) {
            *reasonOut = QStringLiteral("Frog Tarball is running from %1 instead of %2.")
                             .arg(QFileInfo(runningBin).absolutePath(), expectedDir);
        }
        return SelfIntegrationState::RunningOtherCopy;
    }

    const IntegrationStatus intSt = DesktopIntegration::checkStatus(*selfSpec, m_paths);
    if (!intSt.desktopEntryExists || !intSt.iconExists) {
        if (reasonOut) {
            *reasonOut = QStringLiteral("Frog Tarball's app launcher or icon is missing.");
        }
        return SelfIntegrationState::LauncherMissing;
    }
    if (!intSt.desktopEntryValid) {
        if (reasonOut) {
            *reasonOut = QStringLiteral("Frog Tarball's app launcher points to an old path.");
        }
        return SelfIntegrationState::LauncherOutdated;
    }

    return SelfIntegrationState::Integrated;
}

bool AppManager::needsSelfIntegration(QString* reasonOut) const {
    return selfIntegrationState(reasonOut) != SelfIntegrationState::Integrated;
}

bool AppManager::installSelfFromRunningBinary(QString* installedBinPathOut, QString* errorOut) {
    const auto selfSpec = AppRegistry::findById(QStringLiteral("frog-tarball"));
    if (!selfSpec.has_value()) {
        if (errorOut) *errorOut = QStringLiteral("Internal error: self app spec missing");
        return false;
    }

    const QString runningBin = QCoreApplication::applicationFilePath();
    if (!QFileInfo::exists(runningBin)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot locate running Frog Tarball executable");
        return false;
    }

    if (!QDir().mkpath(m_paths.appsDir)) {
        if (errorOut) *errorOut = QStringLiteral("Failed to create apps directory: %1").arg(m_paths.appsDir);
        return false;
    }

    const QString targetDir = m_paths.appInstallDir(selfSpec->installFolder);
    const QString targetBin = QDir(targetDir).filePath(selfSpec->binaryRelPath);

    const bool alreadyInPlace = (canonicalOrAbsolute(runningBin) == canonicalOrAbsolute(targetBin));
    if (!alreadyInPlace) {
        const qint64 pid = static_cast<qint64>(::getpid());
        const QString stagingDir =
            QDir(m_paths.appsDir).filePath(QStringLiteral(".%1.staging.%2").arg(selfSpec->id).arg(pid));
        removePathQuietly(stagingDir);
        if (!QDir().mkpath(stagingDir)) {
            if (errorOut) *errorOut = QStringLiteral("Failed to create staging directory");
            return false;
        }

        const QString stagedBin = QDir(stagingDir).filePath(selfSpec->binaryRelPath);
        if (!QFile::copy(runningBin, stagedBin)) {
            removePathQuietly(stagingDir);
            if (errorOut) *errorOut = QStringLiteral("Failed to copy executable to staging directory");
            return false;
        }
        QFile::setPermissions(stagedBin, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                             QFileDevice::ReadGroup | QFileDevice::ExeGroup |
                                             QFileDevice::ReadOther | QFileDevice::ExeOther);

        const QString currentVer = QStringLiteral("v" FROG_TARBALL_VERSION);
        const TargetChannel ch = Version::isPreReleaseTag(currentVer) ? TargetChannel::PreRelease
                                                                      : TargetChannel::Stable;
        if (!writeMetadata(stagingDir, *selfSpec, currentVer, ch, QString(), QString(), errorOut)) {
            removePathQuietly(stagingDir);
            return false;
        }

        if (!swapDirectoriesAtomically(stagingDir, targetDir, errorOut)) {
            removePathQuietly(stagingDir);
            return false;
        }
    } else {
        // Ensure metadata file exists even when already in place
        if (readMetadataTag(targetDir).isEmpty()) {
            const QString currentVer = QStringLiteral("v" FROG_TARBALL_VERSION);
            const TargetChannel ch = Version::isPreReleaseTag(currentVer) ? TargetChannel::PreRelease
                                                                          : TargetChannel::Stable;
            writeMetadata(targetDir, *selfSpec, currentVer, ch, QString(), QString(), nullptr);
        }
    }

    if (!DesktopIntegration::installDesktopEntry(*selfSpec, m_paths, errorOut)) {
        return false;
    }

    QFile resSvg(selfSpec->desktop.embeddedIconPath);
    if (resSvg.open(QIODevice::ReadOnly)) {
        if (!DesktopIntegration::installIcon(*selfSpec, m_paths, resSvg.readAll(), errorOut)) {
            return false;
        }
    }

    DesktopIntegration::refreshDesktopCaches(m_paths);
    refreshLocalStates();

    if (installedBinPathOut) {
        *installedBinPathOut = targetBin;
    }
    return true;
}

void AppManager::cleanupTaskDirs(const ActiveTask& task) {
    removePathQuietly(task.tempDownloadDir);
    removePathQuietly(task.tempStagingDir);
}

void AppManager::finishOperation(const QString& appId,
                                 bool success,
                                 const QString& message,
                                 bool runDepCheck) {
    if (m_activeTasks.contains(appId)) {
        cleanupTaskDirs(m_activeTasks.value(appId));
        m_activeTasks.remove(appId);
    }

    bool shouldCheckDeps = false;
    if (AppState* st = mutableStateFor(appId)) {
        st->busy = false;
        st->operationStatus.clear();
        st->progressPercent = -1;
        st->lastError = success ? QString() : message;
        refreshLocalState(*st);
        shouldCheckDeps = success && runDepCheck && st->canCheckDependencies();
        emit appStateChanged(appId);
    }

    emit logMessage(appId, message);
    emit operationFinished(appId, success, message);

    if (shouldCheckDeps) {
        checkDependencies(appId, false);
    }
}

} // namespace tu
