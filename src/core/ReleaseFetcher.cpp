#include "core/ReleaseFetcher.h"

#include "core/Version.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>
#include <QUrl>
#include <QXmlStreamReader>
#include <memory>

namespace tu {

namespace {

constexpr int kRequestTimeoutMs = 15000;
constexpr int kMaxAtomCandidatesPerChannel = 5;

QNetworkRequest makeGitHubRequest(const QUrl& url) {
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("frog-tarball/" FROG_TARBALL_VERSION));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(kRequestTimeoutMs);
    return req;
}

bool isHttpNotFound(QNetworkReply* reply) {
    if (!reply) {
        return false;
    }
    if (reply->error() == QNetworkReply::ContentNotFoundError) {
        return true;
    }
    return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404;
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

AtomCandidates ReleaseFetcher::parseAtomFeedCandidates(const QByteArray& xmlData,
                                                       const TagFilter& filter,
                                                       const QDateTime& nowUtc,
                                                       int maxPerChannel) {
    AtomCandidates result;
    if (xmlData.trimmed().isEmpty()) {
        result.error = QStringLiteral("Empty Atom feed response");
        return result;
    }

    const int limit = qMax(1, maxPerChannel);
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
    QSet<QString> seenTags;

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

        if (tag.isEmpty() || seenTags.contains(tag)) {
            return;
        }
        seenTags.insert(tag);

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

        if (matchedPre && result.preRelease.size() < limit) {
            info.isPreRelease = true;
            result.preRelease.push_back(std::move(info));
        } else if (matchedStable && result.stable.size() < limit) {
            info.isPreRelease = false;
            result.stable.push_back(std::move(info));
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
                if (result.stable.size() >= limit && (!wantPre || result.preRelease.size() >= limit)) {
                    break;
                }
            }
        }
    }

    if (xml.hasError() && result.stable.isEmpty() && result.preRelease.isEmpty()) {
        result.error = QStringLiteral("XML parse error: %1").arg(xml.errorString());
    }
    return result;
}

RepoReleases ReleaseFetcher::parseAtomFeed(const QByteArray& xmlData,
                                           const TagFilter& filter,
                                           const QDateTime& nowUtc) {
    const AtomCandidates candidates = parseAtomFeedCandidates(xmlData, filter, nowUtc, 1);
    RepoReleases result;
    result.hadEntries = candidates.hadEntries;
    result.error = candidates.error;
    if (!candidates.stable.isEmpty()) {
        result.stable = candidates.stable.first();
    }
    if (!candidates.preRelease.isEmpty()) {
        result.preRelease = candidates.preRelease.first();
    }
    return result;
}

std::optional<ReleaseInfo> ReleaseFetcher::parseLatestRedirectHtml(
    const QString& effectiveUrl,
    const QByteArray& htmlData,
    const QDateTime& nowUtc) {
    const QUrl parsedUrl(effectiveUrl);
    const QString path = parsedUrl.isValid() && !parsedUrl.path().isEmpty()
                             ? parsedUrl.path()
                             : effectiveUrl;
    const QString marker = QStringLiteral("/releases/tag/");
    const qsizetype idx = path.lastIndexOf(marker);
    if (idx < 0) {
        return std::nullopt;
    }

    QString rawTag = path.mid(idx + marker.size());
    while (rawTag.endsWith(QLatin1Char('/'))) {
        rawTag.chop(1);
    }
    const QString decodedTag = QUrl::fromPercentEncoding(rawTag.toUtf8());
    if (decodedTag.isEmpty()) {
        return std::nullopt;
    }

    ReleaseInfo info;
    info.tag = decodedTag;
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

bool ReleaseFetcher::hasMatchingAsset(const QVector<ReleaseAsset>& assets,
                                      const QString& assetRegex) {
    if (assets.isEmpty()) {
        return false;
    }
    if (assetRegex.isEmpty()) {
        return true;
    }
    const QRegularExpression re(assetRegex);
    for (const auto& asset : assets) {
        if (re.match(asset.fileName).hasMatch()) {
            return true;
        }
    }
    return false;
}

void ReleaseFetcher::fetchRepoReleases(const QString& repo,
                                       const TagFilter& filter,
                                       std::function<void(RepoReleases)> callback) {
    struct FetchJob : std::enable_shared_from_this<FetchJob> {
        QPointer<ReleaseFetcher> fetcher;
        QNetworkAccessManager* nam = nullptr;
        QString repo;
        TagFilter filter;
        std::function<void(RepoReleases)> callback;

        bool latestDone = false;
        bool atomDone = false;
        bool atomRequested = false;

        std::optional<ReleaseInfo> latestStableCandidate;
        QString latestError;
        AtomCandidates atom;

        bool verificationStarted = false;
        bool stableVerifyDone = false;
        bool preVerifyDone = false;
        bool finished = false;

        QVector<ReleaseInfo> stableQueue;
        QSet<QString> stableQueuedTags;
        qsizetype stableIdx = 0;
        std::optional<ReleaseInfo> verifiedStable;
        QString stableVerifyError;

        QVector<ReleaseInfo> preQueue;
        qsizetype preIdx = 0;
        std::optional<ReleaseInfo> verifiedPre;
        QString preVerifyError;

        void start() {
            if (filter.useLatestRedirectForStable) {
                fetchLatest();
                if (filter.trackPreReleases) {
                    fetchAtom([job = shared_from_this()]() {
                        job->beginVerificationIfReady();
                    });
                } else {
                    atomDone = true;
                }
            } else {
                latestDone = true;
                fetchAtom([job = shared_from_this()]() {
                    job->beginVerificationIfReady();
                });
            }
        }

        void fetchLatest() {
            const QUrl latestUrl(QStringLiteral("https://github.com/%1/releases/latest").arg(repo));
            QNetworkReply* reply = nam->get(makeGitHubRequest(latestUrl));
            QObject::connect(reply, &QNetworkReply::finished, fetcher,
                             [job = shared_from_this(), reply]() {
                                 reply->deleteLater();
                                 if (!job->fetcher || job->finished) {
                                     return;
                                 }
                                 if (reply->error() != QNetworkReply::NoError) {
                                     if (!isHttpNotFound(reply)) {
                                         job->latestError =
                                             QStringLiteral("Network error fetching latest release: %1")
                                                 .arg(reply->errorString());
                                     }
                                 } else {
                                     const QString effUrl = reply->url().toString();
                                     if (auto stable = parseLatestRedirectHtml(effUrl, reply->readAll());
                                         stable.has_value()) {
                                         if (job->filter.stableTagRegex.isEmpty() ||
                                             QRegularExpression(job->filter.stableTagRegex)
                                                 .match(stable->tag)
                                                 .hasMatch()) {
                                             job->latestStableCandidate = std::move(stable);
                                         }
                                     }
                                 }
                                 job->latestDone = true;
                                 job->beginVerificationIfReady();
                             });
        }

        void fetchAtom(std::function<void()> onDone) {
            atomRequested = true;
            const QUrl atomUrl(QStringLiteral("https://github.com/%1/releases.atom").arg(repo));
            QNetworkReply* reply = nam->get(makeGitHubRequest(atomUrl));
            QObject::connect(reply, &QNetworkReply::finished, fetcher,
                             [job = shared_from_this(), reply, done = std::move(onDone)]() mutable {
                                 reply->deleteLater();
                                 if (!job->fetcher || job->finished) {
                                     return;
                                 }
                                 if (reply->error() != QNetworkReply::NoError) {
                                     job->atom.error =
                                         QStringLiteral("Network error fetching releases: %1")
                                             .arg(reply->errorString());
                                 } else {
                                     job->atom = parseAtomFeedCandidates(reply->readAll(),
                                                                         job->filter,
                                                                         QDateTime::currentDateTimeUtc(),
                                                                         kMaxAtomCandidatesPerChannel);
                                 }
                                 job->atomDone = true;
                                 done();
                             });
        }

        void appendStableCandidate(const ReleaseInfo& info) {
            if (stableQueuedTags.contains(info.tag)) {
                return;
            }
            stableQueuedTags.insert(info.tag);
            stableQueue.push_back(info);
        }

        void beginVerificationIfReady() {
            if (verificationStarted || !latestDone || !atomDone) {
                return;
            }
            verificationStarted = true;

            if (latestStableCandidate.has_value()) {
                appendStableCandidate(*latestStableCandidate);
            }
            if (atomRequested && atom.error.isEmpty() &&
                (!filter.useLatestRedirectForStable || filter.allowAtomStableFallback)) {
                for (const auto& cand : atom.stable) {
                    appendStableCandidate(cand);
                }
            }
            if (filter.trackPreReleases && atomRequested && atom.error.isEmpty()) {
                preQueue = atom.preRelease;
            }

            verifyChannel(false);
            verifyChannel(true);
        }

        void verifyChannel(bool isPreRelease) {
            if (!fetcher || finished) {
                return;
            }

            auto& queue = isPreRelease ? preQueue : stableQueue;
            auto& idx = isPreRelease ? preIdx : stableIdx;

            if (idx >= queue.size()) {
                // If /releases/latest yielded no downloadable stable release and we haven't
                // fetched releases.atom yet, lazily fetch Atom candidates when permitted.
                if (!isPreRelease && !atomRequested && filter.allowAtomStableFallback &&
                    latestError.isEmpty()) {
                    fetchAtom([job = shared_from_this()]() {
                        if (!job->fetcher || job->finished) {
                            return;
                        }
                        if (job->atom.error.isEmpty()) {
                            for (const auto& cand : job->atom.stable) {
                                job->appendStableCandidate(cand);
                            }
                        }
                        if (job->stableIdx < job->stableQueue.size()) {
                            job->verifyChannel(false);
                        } else {
                            job->stableVerifyDone = true;
                            job->maybeFinish();
                        }
                    });
                    return;
                }

                if (isPreRelease) {
                    preVerifyDone = true;
                } else {
                    stableVerifyDone = true;
                }
                maybeFinish();
                return;
            }

            const ReleaseInfo candidate = queue[idx++];
            fetcher->fetchReleaseAssets(
                repo, candidate.tag,
                [job = shared_from_this(), isPreRelease, candidate](AssetsResult assetsRes) {
                    if (!job->fetcher || job->finished) {
                        return;
                    }
                    if (assetsRes.networkError) {
                        if (isPreRelease) {
                            job->preVerifyError = assetsRes.error;
                            job->preVerifyDone = true;
                        } else {
                            job->stableVerifyError = assetsRes.error;
                            job->stableVerifyDone = true;
                        }
                        job->maybeFinish();
                        return;
                    }

                    if (hasMatchingAsset(assetsRes.assets, job->filter.assetRegex)) {
                        if (isPreRelease) {
                            job->verifiedPre = candidate;
                            job->preVerifyDone = true;
                        } else {
                            job->verifiedStable = candidate;
                            job->stableVerifyDone = true;
                        }
                        job->maybeFinish();
                        return;
                    }

                    // Tag exists without a matching downloadable tarball (e.g. bare Git tag
                    // or CI build still in progress) — skip it and try the next candidate.
                    job->verifyChannel(isPreRelease);
                });
        }

        void maybeFinish() {
            if (finished || !stableVerifyDone || !preVerifyDone) {
                return;
            }
            finished = true;

            RepoReleases out;
            out.stable = verifiedStable;
            out.preRelease = verifiedPre;
            out.hadEntries = latestStableCandidate.has_value() || atom.hadEntries;

            if (!out.stable.has_value() && !out.preRelease.has_value()) {
                if (!latestError.isEmpty()) {
                    out.error = latestError;
                } else if (!stableVerifyError.isEmpty()) {
                    out.error = stableVerifyError;
                } else if (!atom.error.isEmpty()) {
                    out.error = atom.error;
                } else if (!preVerifyError.isEmpty()) {
                    out.error = preVerifyError;
                }
            }

            if (callback) {
                auto cb = std::move(callback);
                cb(std::move(out));
            }
        }
    };

    auto job = std::make_shared<FetchJob>();
    job->fetcher = this;
    job->nam = m_nam;
    job->repo = repo;
    job->filter = filter;
    job->callback = std::move(callback);
    job->start();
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
            res.networkError = !isHttpNotFound(reply);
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
