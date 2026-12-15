#include "core/ReleaseFetcher.h"

#include "core/Version.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimeZone>
#include <QUrl>
#include <QXmlStreamReader>

namespace tu {

namespace {

constexpr int kRequestTimeoutMs = 15000;

QNetworkRequest makeGitHubRequest(const QUrl& url) {
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("frog-tarball/" FROG_TARBALL_VERSION));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(kRequestTimeoutMs);
    return req;
}

} // namespace

ReleaseFetcher::ReleaseFetcher(QNetworkAccessManager* nam, QObject* parent)
    : QObject(parent), m_nam(nam) {}

void ReleaseFetcher::formatDateAndAge(const QString& isoTimestamp,
                                      QString& dateStrOut,
                                      QString& ageStrOut,
                                      QString& isoUtcOut,
                                      const QDateTime& nowUtc) {
    dateStrOut = QStringLiteral("-");
    ageStrOut.clear();
    isoUtcOut.clear();

    if (isoTimestamp.trimmed().isEmpty()) {
        return;
    }

    QDateTime dt = QDateTime::fromString(isoTimestamp.trimmed(), Qt::ISODateWithMs);
    if (!dt.isValid()) {
        dt = QDateTime::fromString(isoTimestamp.trimmed(), Qt::ISODate);
    }
    if (!dt.isValid()) {
        return;
    }

    const QDateTime dtUtc = dt.toUTC();
    const QDateTime dtLocal = dtUtc.toLocalTime();
    dateStrOut = dtLocal.toString(QStringLiteral("yyyy-MM-dd"));
    isoUtcOut = dtUtc.toString(QStringLiteral("yyyy-MM-dd'T'HH:mm:ss'Z'"));

    const qint64 secs = dtUtc.secsTo(nowUtc);
    const qint64 days = secs / 86400;
    if (days <= 0) {
        ageStrOut = QStringLiteral("today");
    } else if (days == 1) {
        ageStrOut = QStringLiteral("yesterday");
    } else if (days < 30) {
        ageStrOut = QStringLiteral("%1d").arg(days);
    } else if (days < 365) {
        ageStrOut = QStringLiteral("%1mo").arg(days / 30);
    } else {
        ageStrOut = QStringLiteral("%1y").arg(days / 365);
    }
}

RepoReleases ReleaseFetcher::parseAtomFeed(const QByteArray& xmlData,
                                           const TagFilter& filter,
                                           const QDateTime& nowUtc) {
    RepoReleases result;
    if (xmlData.trimmed().isEmpty()) {
        result.error = QStringLiteral("Empty Atom feed response");
        return result;
    }

    const bool hasCustomStable = !filter.stableTagRegex.isEmpty();
    const bool hasCustomPre = !filter.preReleaseTagRegex.isEmpty();
    const QRegularExpression stableRe(filter.stableTagRegex);
    const QRegularExpression preRe(filter.preReleaseTagRegex);

    QXmlStreamReader xml(xmlData);
    bool inEntry = false;
    QString title;
    QString href;
    QString updated;
    QString published;

    auto finishEntry = [&]() {
        result.hadEntries = true;
        QString fullUrl = href;
        if (fullUrl.startsWith(QLatin1Char('/'))) {
            fullUrl = QStringLiteral("https://github.com") + fullUrl;
        }

        QString tag;
        const QString marker = QStringLiteral("/releases/tag/");
        const qsizetype idx = fullUrl.lastIndexOf(marker);
        if (idx >= 0) {
            tag = QUrl::fromPercentEncoding(fullUrl.mid(idx + marker.size()).toUtf8());
        } else {
            tag = title.trimmed();
        }

        if (tag.isEmpty()) {
            return;
        }

        const QString iso = !updated.isEmpty() ? updated : published;
        ReleaseInfo info;
        info.tag = tag;
        info.htmlUrl = fullUrl;
        formatDateAndAge(iso, info.dateStr, info.ageStr, info.isoUtc, nowUtc);

        bool matchedPre = false;
        bool matchedStable = false;

        if (hasCustomPre || hasCustomStable) {
            if (hasCustomPre && preRe.match(tag).hasMatch()) {
                matchedPre = true;
            } else if (hasCustomStable && stableRe.match(tag).hasMatch()) {
                matchedStable = true;
            }
        } else {
            if (Version::isPreReleaseTag(tag)) {
                matchedPre = true;
            } else {
                matchedStable = true;
            }
        }

        if (matchedPre && !result.preRelease.has_value()) {
            info.isPreRelease = true;
            result.preRelease = info;
        } else if (matchedStable && !result.stable.has_value()) {
            info.isPreRelease = false;
            result.stable = info;
        }
    };

    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::StartElement) {
            const QStringView name = xml.name();
            if (name == u"entry") {
                inEntry = true;
                title.clear();
                href.clear();
                updated.clear();
                published.clear();
            } else if (inEntry) {
                if (name == u"link") {
                    const auto attrs = xml.attributes();
                    const QString rel = attrs.value(QLatin1String("rel")).toString();
                    const QString linkHref = attrs.value(QLatin1String("href")).toString();
                    if (!linkHref.isEmpty() && (rel == QStringLiteral("alternate") || href.isEmpty())) {
                        href = linkHref;
                    }
                } else if (name == u"title") {
                    title = xml.readElementText();
                } else if (name == u"updated") {
                    updated = xml.readElementText().trimmed();
                } else if (name == u"published") {
                    published = xml.readElementText().trimmed();
                }
            }
        } else if (token == QXmlStreamReader::EndElement) {
            if (xml.name() == u"entry" && inEntry) {
                finishEntry();
                inEntry = false;
                const bool wantPre = hasCustomPre || !hasCustomStable;
                if (result.stable.has_value() && (!wantPre || result.preRelease.has_value())) {
                    break;
                }
            }
        }
    }

    if (xml.hasError() && !result.stable.has_value() && !result.preRelease.has_value()) {
        result.error = QStringLiteral("XML parse error: %1").arg(xml.errorString());
    }
    return result;
}

std::optional<ReleaseInfo> ReleaseFetcher::parseLatestRedirectHtml(
    const QString& effectiveUrl,
    const QByteArray& htmlData,
    const QDateTime& nowUtc) {
    const QString marker = QStringLiteral("/releases/tag/");
    const qsizetype idx = effectiveUrl.lastIndexOf(marker);
    if (idx < 0) {
        return std::nullopt;
    }

    ReleaseInfo info;
    info.tag = QUrl::fromPercentEncoding(effectiveUrl.mid(idx + marker.size()).toUtf8());
    info.htmlUrl = effectiveUrl;
    info.isPreRelease = false;

    static const QRegularExpression dtRe(QStringLiteral(R"RE(<relative-time[^>]*datetime="([^"]+)")RE"));
    const auto m = dtRe.match(QString::fromUtf8(htmlData));
    if (m.hasMatch()) {
        formatDateAndAge(m.captured(1), info.dateStr, info.ageStr, info.isoUtc, nowUtc);
    } else {
        info.dateStr = QStringLiteral("-");
    }
    return info;
}

QVector<ReleaseAsset> ReleaseFetcher::parseExpandedAssetsHtml(const QString& repo,
                                                              const QByteArray& htmlData) {
    QVector<ReleaseAsset> out;
    const QString html = QString::fromUtf8(htmlData);
    const QString escapedRepo = QRegularExpression::escape(repo);

    const QRegularExpression liRe(
        QStringLiteral(R"(<li\b[^>]*class="[^"]*Box-row[^"]*"[^>]*>.*?</li>)"),
        QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpression hrefRe(
        QStringLiteral(R"RE(href="(/%1/releases/download/[^"]+)")RE").arg(escapedRepo));
    const QRegularExpression shaRe(QStringLiteral(R"(sha256:([0-9a-fA-F]{64}))"));

    auto addAsset = [&](const QString& relHref, const QString& sha) {
        const qsizetype slash = relHref.lastIndexOf(QLatin1Char('/'));
        if (slash < 0 || slash + 1 >= relHref.size()) {
            return;
        }
        ReleaseAsset asset;
        asset.fileName = QUrl::fromPercentEncoding(relHref.mid(slash + 1).toUtf8());
        asset.downloadUrl = QStringLiteral("https://github.com") + relHref;
        asset.sha256 = sha.toLower();
        out.push_back(asset);
    };

    auto liIt = liRe.globalMatch(html);
    while (liIt.hasNext()) {
        const QString block = liIt.next().captured(0);
        const auto mHref = hrefRe.match(block);
        if (!mHref.hasMatch()) {
            continue;
        }
        const auto mSha = shaRe.match(block);
        addAsset(mHref.captured(1), mSha.hasMatch() ? mSha.captured(1) : QString());
    }

    // Fallback if GitHub's HTML list markup changes: scan for download hrefs directly
    if (out.isEmpty()) {
        auto hrefIt = hrefRe.globalMatch(html);
        while (hrefIt.hasNext()) {
            addAsset(hrefIt.next().captured(1), QString());
        }
    }

    return out;
}

void ReleaseFetcher::fetchRepoReleases(const QString& repo,
                                       const TagFilter& filter,
                                       std::function<void(RepoReleases)> callback) {
    if (filter.useLatestRedirectForStable) {
        const QUrl latestUrl(QStringLiteral("https://github.com/%1/releases/latest").arg(repo));
        QNetworkReply* latestReply = m_nam->get(makeGitHubRequest(latestUrl));
        connect(latestReply, &QNetworkReply::finished, this,
                [latestReply, filter, cb = std::move(callback)]() mutable {
                    latestReply->deleteLater();
                    RepoReleases out;
                    if (latestReply->error() != QNetworkReply::NoError) {
                        out.error = QStringLiteral("Network error fetching latest release: %1")
                                        .arg(latestReply->errorString());
                        cb(std::move(out));
                        return;
                    }
                    const QString effUrl = latestReply->url().toString();
                    if (auto stable = parseLatestRedirectHtml(effUrl, latestReply->readAll());
                        stable.has_value()) {
                        if (filter.stableTagRegex.isEmpty() ||
                            QRegularExpression(filter.stableTagRegex).match(stable->tag).hasMatch()) {
                            out.hadEntries = true;
                            out.stable = std::move(stable);
                        }
                    } else {
                        out.error = QStringLiteral("Could not determine latest stable release tag");
                    }
                    cb(std::move(out));
                });
        return;
    }

    const QUrl atomUrl(QStringLiteral("https://github.com/%1/releases.atom").arg(repo));
    QNetworkReply* reply = m_nam->get(makeGitHubRequest(atomUrl));

    connect(reply, &QNetworkReply::finished, this,
            [this, reply, repo, filter, cb = std::move(callback)]() mutable {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError) {
                    RepoReleases err;
                    err.error = QStringLiteral("Network error fetching releases: %1").arg(reply->errorString());
                    cb(std::move(err));
                    return;
                }

                RepoReleases parsed = parseAtomFeed(reply->readAll(), filter);
                if (!parsed.error.isEmpty()) {
                    cb(std::move(parsed));
                    return;
                }

                // If the Atom feed only contained pre-releases, fall back to /releases/latest
                if (!parsed.stable.has_value() && parsed.hadEntries) {
                    const QUrl latestUrl(QStringLiteral("https://github.com/%1/releases/latest").arg(repo));
                    QNetworkReply* latestReply = m_nam->get(makeGitHubRequest(latestUrl));
                    connect(latestReply, &QNetworkReply::finished, this,
                            [latestReply, filter, parsed = std::move(parsed), cb = std::move(cb)]() mutable {
                                latestReply->deleteLater();
                                if (latestReply->error() == QNetworkReply::NoError) {
                                    const QString effUrl = latestReply->url().toString();
                                    if (auto stable = parseLatestRedirectHtml(effUrl, latestReply->readAll());
                                        stable.has_value()) {
                                        if (filter.stableTagRegex.isEmpty() ||
                                            QRegularExpression(filter.stableTagRegex).match(stable->tag).hasMatch()) {
                                            parsed.stable = std::move(stable);
                                        }
                                    }
                                }
                                cb(std::move(parsed));
                            });
                    return;
                }

                cb(std::move(parsed));
            });
}

void ReleaseFetcher::fetchReleaseAssets(const QString& repo,
                                        const QString& tag,
                                        std::function<void(AssetsResult)> callback) {
    const QString encodedTag = QString::fromUtf8(QUrl::toPercentEncoding(tag));
    const QUrl assetsUrl(
        QStringLiteral("https://github.com/%1/releases/expanded_assets/%2").arg(repo, encodedTag));
    QNetworkReply* reply = m_nam->get(makeGitHubRequest(assetsUrl));

    connect(reply, &QNetworkReply::finished, this, [reply, repo, cb = std::move(callback)]() mutable {
        reply->deleteLater();
        AssetsResult res;
        if (reply->error() != QNetworkReply::NoError) {
            res.error = QStringLiteral("Failed to fetch release assets: %1").arg(reply->errorString());
            cb(std::move(res));
            return;
        }
        res.assets = parseExpandedAssetsHtml(repo, reply->readAll());
        if (res.assets.isEmpty()) {
            res.error = QStringLiteral("No downloadable assets found for this release");
        }
        cb(std::move(res));
    });
}

} // namespace tu
