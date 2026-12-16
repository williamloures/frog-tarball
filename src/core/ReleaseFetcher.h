#pragma once

#include <QDateTime>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QVector>
#include <functional>
#include <optional>

namespace tu {

struct TagFilter {
    QString stableTagRegex;
    QString preReleaseTagRegex;
    QString assetRegex;
    bool trackPreReleases = true;
    bool useLatestRedirectForStable = true;
    bool allowAtomStableFallback = true;
};

struct ReleaseInfo {
    QString tag;
    QString dateStr;   // yyyy-MM-dd (local time)
    QString ageStr;    // "today", "yesterday", "5d", "2mo", "1y"
    QString isoUtc;    // yyyy-MM-ddTHH:mm:ssZ
    QString htmlUrl;
    bool isPreRelease = false;
};

struct AtomCandidates {
    QVector<ReleaseInfo> stable;
    QVector<ReleaseInfo> preRelease;
    bool hadEntries = false;
    QString error;
};

struct RepoReleases {
    std::optional<ReleaseInfo> stable;
    std::optional<ReleaseInfo> preRelease;
    bool hadEntries = false;
    QString error;
};

struct ReleaseAsset {
    QString fileName;
    QString downloadUrl;
    QString sha256; // Empty if not published on GitHub expanded_assets page
};

struct AssetsResult {
    QVector<ReleaseAsset> assets;
    QString error;
    bool networkError = false;
};

class ReleaseFetcher : public QObject {
    Q_OBJECT
public:
    explicit ReleaseFetcher(QNetworkAccessManager* nam, QObject* parent = nullptr);

    // Fetches latest stable (via /releases/latest so unreleased git tags are ignored) and
    // optional latest pre-release (via releases.atom), verifying via /releases/expanded_assets/<tag>
    // that each selected release actually has a downloadable asset matching filter.assetRegex.
    void fetchRepoReleases(const QString& repo,
                           const TagFilter& filter,
                           std::function<void(RepoReleases)> callback);

    // Fetches downloadable asset links + optional SHA-256 digests from
    // /releases/expanded_assets/<tag> (no GitHub REST API needed).
    void fetchReleaseAssets(const QString& repo,
                            const QString& tag,
                            std::function<void(AssetsResult)> callback);

    // Pure helpers (unit-testable offline)
    static AtomCandidates parseAtomFeedCandidates(const QByteArray& xmlData,
                                                  const TagFilter& filter = {},
                                                  const QDateTime& nowUtc = QDateTime::currentDateTimeUtc(),
                                                  int maxPerChannel = 5);
    static RepoReleases parseAtomFeed(const QByteArray& xmlData,
                                      const TagFilter& filter = {},
                                      const QDateTime& nowUtc = QDateTime::currentDateTimeUtc());
    static std::optional<ReleaseInfo> parseLatestRedirectHtml(
        const QString& effectiveUrl,
        const QByteArray& htmlData,
        const QDateTime& nowUtc = QDateTime::currentDateTimeUtc());
    static QVector<ReleaseAsset> parseExpandedAssetsHtml(const QString& repo,
                                                         const QByteArray& htmlData);
    static bool hasMatchingAsset(const QVector<ReleaseAsset>& assets,
                                 const QString& assetRegex);
    static void formatDateAndAge(const QString& isoTimestamp,
                                 QString& dateStrOut,
                                 QString& ageStrOut,
                                 QString& isoUtcOut,
                                 const QDateTime& nowUtc = QDateTime::currentDateTimeUtc());

private:
    QNetworkAccessManager* m_nam = nullptr;
};

} // namespace tu
