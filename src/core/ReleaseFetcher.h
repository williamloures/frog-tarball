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
    bool useLatestRedirectForStable = false;
};

struct ReleaseInfo {
    QString tag;
    QString dateStr;   // yyyy-MM-dd (local time)
    QString ageStr;    // "today", "yesterday", "5d", "2mo", "1y"
    QString isoUtc;    // yyyy-MM-ddTHH:mm:ssZ
    QString htmlUrl;
    bool isPreRelease = false;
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
};

class ReleaseFetcher : public QObject {
    Q_OBJECT
public:
    explicit ReleaseFetcher(QNetworkAccessManager* nam, QObject* parent = nullptr);

    // Fetches latest stable + latest pre-release for a GitHub repo via releases.atom
    // (with /releases/latest HTML fallback when no custom stableTagRegex is set and all Atom entries are pre-releases).
    void fetchRepoReleases(const QString& repo,
                           const TagFilter& filter,
                           std::function<void(RepoReleases)> callback);

    // Fetches downloadable asset links + optional SHA-256 digests from
    // /releases/expanded_assets/<tag> (no GitHub REST API needed).
    void fetchReleaseAssets(const QString& repo,
                            const QString& tag,
                            std::function<void(AssetsResult)> callback);

    // Pure helpers (unit-testable offline)
    static RepoReleases parseAtomFeed(const QByteArray& xmlData,
                                      const TagFilter& filter = {},
                                      const QDateTime& nowUtc = QDateTime::currentDateTimeUtc());
    static std::optional<ReleaseInfo> parseLatestRedirectHtml(
        const QString& effectiveUrl,
        const QByteArray& htmlData,
        const QDateTime& nowUtc = QDateTime::currentDateTimeUtc());
    static QVector<ReleaseAsset> parseExpandedAssetsHtml(const QString& repo,
                                                         const QByteArray& htmlData);
    static void formatDateAndAge(const QString& isoTimestamp,
                                 QString& dateStrOut,
                                 QString& ageStrOut,
                                 QString& isoUtcOut,
                                 const QDateTime& nowUtc = QDateTime::currentDateTimeUtc());

private:
    QNetworkAccessManager* m_nam = nullptr;
};

} // namespace tu
