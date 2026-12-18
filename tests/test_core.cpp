#include "core/AppManager.h"
#include "core/AppRegistry.h"
#include "core/ArchiveExtractor.h"
#include "core/AsarReader.h"
#include "core/DependencyChecker.h"
#include "core/DesktopIntegration.h"
#include "core/Paths.h"
#include "core/ReleaseFetcher.h"
#include "core/Version.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <QtTest/QtTest>
#include <archive.h>
#include <archive_entry.h>

using namespace tu;

namespace {

bool writeSyntheticAsar(const QString& asarPath, const QByteArray& pkgJsonBytes) {
    QJsonObject pkgMeta;
    pkgMeta.insert(QStringLiteral("size"), pkgJsonBytes.size());
    pkgMeta.insert(QStringLiteral("offset"), QStringLiteral("0"));

    QJsonObject files;
    files.insert(QStringLiteral("package.json"), pkgMeta);

    QJsonObject header;
    header.insert(QStringLiteral("files"), files);

    QByteArray jsonBytes = QJsonDocument(header).toJson(QJsonDocument::Compact);
    const quint32 jsonSize = static_cast<quint32>(jsonBytes.size());
    const quint32 padLen = (4U - (jsonSize % 4U)) % 4U;
    jsonBytes.append(static_cast<qsizetype>(padLen), '\0');

    const quint32 pickleSize = 4U + static_cast<quint32>(jsonBytes.size());
    const quint32 headerSize = 4U + pickleSize;

    QByteArray buf;
    buf.resize(16);
    qToLittleEndian<quint32>(4U, reinterpret_cast<uchar*>(buf.data() + 0));
    qToLittleEndian<quint32>(headerSize, reinterpret_cast<uchar*>(buf.data() + 4));
    qToLittleEndian<quint32>(pickleSize, reinterpret_cast<uchar*>(buf.data() + 8));
    qToLittleEndian<quint32>(jsonSize, reinterpret_cast<uchar*>(buf.data() + 12));
    buf.append(jsonBytes);
    buf.append(pkgJsonBytes);

    QDir().mkpath(QFileInfo(asarPath).absolutePath());
    QFile f(asarPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    return f.write(buf) == buf.size();
}

struct TarEntrySpec {
    QString path;
    QByteArray content;
    mode_t mode = AE_IFREG | 0644;
    QString symlinkTarget;
};

bool writeTarGz(const QString& tarPath, const QVector<TarEntrySpec>& entries) {
    archive* a = archive_write_new();
    if (!a) return false;
    archive_write_add_filter_gzip(a);
    archive_write_set_format_pax_restricted(a);
    if (archive_write_open_filename(a, QFile::encodeName(tarPath).constData()) != ARCHIVE_OK) {
        archive_write_free(a);
        return false;
    }

    for (const auto& item : entries) {
        archive_entry* e = archive_entry_new();
        const QByteArray p = item.path.toUtf8();
        archive_entry_set_pathname(e, p.constData());
        archive_entry_set_filetype(e, item.mode & AE_IFMT);
        archive_entry_set_perm(e, item.mode & 0777);
        if ((item.mode & AE_IFMT) == AE_IFLNK) {
            const QByteArray t = item.symlinkTarget.toUtf8();
            archive_entry_set_symlink(e, t.constData());
            archive_entry_set_size(e, 0);
        } else if ((item.mode & AE_IFMT) == AE_IFREG) {
            archive_entry_set_size(e, item.content.size());
        } else {
            archive_entry_set_size(e, 0);
        }

        if (archive_write_header(a, e) != ARCHIVE_OK) {
            archive_entry_free(e);
            archive_write_close(a);
            archive_write_free(a);
            return false;
        }
        if ((item.mode & AE_IFMT) == AE_IFREG && !item.content.isEmpty()) {
            archive_write_data(a, item.content.constData(), static_cast<size_t>(item.content.size()));
        }
        archive_entry_free(e);
    }

    archive_write_close(a);
    archive_write_free(a);
    return true;
}

void writeTextFile(const QString& path, const QByteArray& data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(f.write(data), data.size());
}

struct MockHttpResponse {
    QUrl effectiveUrl;
    QByteArray body;
    int httpStatus = 200;
    QNetworkReply::NetworkError error = QNetworkReply::NoError;
    QString errorString;
};

class MockNetworkReply : public QNetworkReply {
public:
    MockNetworkReply(const QNetworkRequest& req, const MockHttpResponse& resp, QObject* parent)
        : QNetworkReply(parent), m_data(resp.body) {
        setRequest(req);
        setOperation(QNetworkAccessManager::GetOperation);
        setUrl(resp.effectiveUrl.isValid() ? resp.effectiveUrl : req.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, resp.httpStatus);
        if (resp.error != QNetworkReply::NoError) {
            setError(resp.error, resp.errorString.isEmpty() ? QStringLiteral("Mock network error")
                                                            : resp.errorString);
        }
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        QTimer::singleShot(0, this, [this]() {
            setFinished(true);
            emit finished();
        });
    }

    void abort() override {}
    qint64 bytesAvailable() const override {
        return m_data.size() - m_offset + QIODevice::bytesAvailable();
    }
    bool isSequential() const override { return true; }

protected:
    qint64 readData(char* data, qint64 maxSize) override {
        if (m_offset >= m_data.size()) {
            return 0;
        }
        const qint64 n = qMin(maxSize, static_cast<qint64>(m_data.size() - m_offset));
        memcpy(data, m_data.constData() + m_offset, static_cast<size_t>(n));
        m_offset += n;
        return n;
    }

private:
    QByteArray m_data;
    qint64 m_offset = 0;
};

class MockNetworkAccessManager : public QNetworkAccessManager {
public:
    QHash<QString, MockHttpResponse> routes;
    QStringList requestedUrls;

protected:
    QNetworkReply* createRequest(Operation op,
                                 const QNetworkRequest& req,
                                 QIODevice* outgoingData = nullptr) override {
        Q_UNUSED(op);
        Q_UNUSED(outgoingData);
        const QString urlStr = req.url().toString();
        requestedUrls.push_back(urlStr);
        auto it = routes.constFind(urlStr);
        if (it != routes.constEnd()) {
            return new MockNetworkReply(req, it.value(), this);
        }
        MockHttpResponse notFound;
        notFound.httpStatus = 404;
        notFound.error = QNetworkReply::ContentNotFoundError;
        notFound.errorString = QStringLiteral("Not Found");
        return new MockNetworkReply(req, notFound, this);
    }
};

} // namespace

class TestCore : public QObject {
    Q_OBJECT

private slots:
    void testVersionPreReleaseAndCompare();
    void testProtonVersionsAndCachyTagFilter();
    void testAssetRegexMatching();
    void testAsarReader();
    void testAtomAndAssetsParsing();
    void testArchiveExtractorStripAndSecurity();
    void testAtomicSwapAndRollback();
    void testDesktopIntegrationInSandbox();
    void testProtonCompatToolIsolation();
    void testCleanAppAndSelfAssetRegex();
    void testTeamsForLinuxAndRecreateIntegration();
    void testReleaseFetcherSkipsUnreleasedTagsAndVerifiesAssets();
    void testDependencyChecker();
    void testCompatVdfCheckEnvExecAndOrphanPruning();
};

void TestCore::testVersionPreReleaseAndCompare() {
    QVERIFY(!Version::isPreReleaseTag(QStringLiteral("7.2.3")));
    QVERIFY(!Version::isPreReleaseTag(QStringLiteral("v2.22.4")));
    QVERIFY(Version::isPreReleaseTag(QStringLiteral("7.2.4-nightly.3")));
    QVERIFY(Version::isPreReleaseTag(QStringLiteral("v3.0.0-beta.3")));
    QVERIFY(Version::isPreReleaseTag(QStringLiteral("1.0.0-rc.1")));

    QCOMPARE(Version::compare(QStringLiteral("7.2.3"), QStringLiteral("v7.2.3")), VersionCompare::Same);
    QCOMPARE(Version::compare(QStringLiteral("7.2.3"), QStringLiteral("v7.2.4")), VersionCompare::Older);
    QCOMPARE(Version::compare(QStringLiteral("7.2.4-nightly.3"), QStringLiteral("v7.2.3")), VersionCompare::Newer);
    QCOMPARE(Version::compare(QStringLiteral("7.2.4-nightly.2"), QStringLiteral("v7.2.4-nightly.3")), VersionCompare::Older);
    QCOMPARE(Version::compare(QStringLiteral("3.0.0-beta.3"), QStringLiteral("v3.0.0")), VersionCompare::Older);
    QCOMPARE(Version::compare(QStringLiteral("v3.0.0"), QStringLiteral("3.0.0-beta.3")), VersionCompare::Newer);
}

void TestCore::testProtonVersionsAndCachyTagFilter() {
    // Proton-GE
    QVERIFY(!Version::isPreReleaseTag(QStringLiteral("GE-Proton11-19")));
    QCOMPARE(Version::compare(QStringLiteral("GE-Proton11-18"), QStringLiteral("GE-Proton11-19")), VersionCompare::Older);
    QCOMPARE(Version::compare(QStringLiteral("GE-Proton11-19"), QStringLiteral("GE-Proton11-19")), VersionCompare::Same);
    QCOMPARE(Version::compare(QStringLiteral("GE-Proton11-20"), QStringLiteral("GE-Proton11-19")), VersionCompare::Newer);

    // Proton-CachyOS
    QVERIFY(!Version::isPreReleaseTag(QStringLiteral("cachyos-11.0-20261203-slr")));
    QVERIFY(Version::isPreReleaseTag(QStringLiteral("cachyos-11.0-20261204-nightly")));
    QCOMPARE(Version::compare(QStringLiteral("cachyos-11.0-20261203-slr"),
                              QStringLiteral("cachyos-11.0-20261204-nightly")),
             VersionCompare::Older);
    QCOMPARE(Version::compare(QStringLiteral("cachyos-11.0-20261203-nightly"),
                              QStringLiteral("cachyos-11.0-20261203-slr")),
             VersionCompare::Older);

    // Proton-CachyOS Atom feed tag filtering must skip -base and -native
    const QByteArray cachyAtom = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom">
  <entry>
    <title>cachyos-11.0-20261204-nightly</title>
    <link rel="alternate" href="/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261204-nightly"/>
    <updated>2026-12-04T12:00:00Z</updated>
  </entry>
  <entry>
    <title>cachyos-11.0-20261204-base</title>
    <link rel="alternate" href="/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261204-base"/>
    <updated>2026-12-04T10:00:00Z</updated>
  </entry>
  <entry>
    <title>cachyos-11.0-20261203-native</title>
    <link rel="alternate" href="/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261203-native"/>
    <updated>2026-12-03T18:00:00Z</updated>
  </entry>
  <entry>
    <title>cachyos-11.0-20261203-slr</title>
    <link rel="alternate" href="/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261203-slr"/>
    <updated>2026-12-03T12:00:00Z</updated>
  </entry>
</feed>)XML";

    const auto cachySpec = AppRegistry::findById(QStringLiteral("proton-cachyos"));
    QVERIFY(cachySpec.has_value());
    TagFilter filter;
    filter.stableTagRegex = cachySpec->stableTagRegex;
    filter.preReleaseTagRegex = cachySpec->preReleaseTagRegex;
    const RepoReleases res = ReleaseFetcher::parseAtomFeed(cachyAtom, filter);
    QVERIFY(res.error.isEmpty());
    QVERIFY(res.stable.has_value());
    QVERIFY(res.preRelease.has_value());
    QCOMPARE(res.stable->tag, QStringLiteral("cachyos-11.0-20261203-slr"));
    QCOMPARE(res.preRelease->tag, QStringLiteral("cachyos-11.0-20261204-nightly"));
}

void TestCore::testAssetRegexMatching() {
    const auto cachy = AppRegistry::findById(QStringLiteral("proton-cachyos"));
    QVERIFY(cachy.has_value());
    const QRegularExpression cachyRe(cachy->assetRegex);
    QVERIFY(cachyRe.match(QStringLiteral("proton-cachyos-11.0-20261203-slr-x86_64_v3.tar.xz")).hasMatch());
    QVERIFY(cachyRe.match(QStringLiteral("proton-cachyos-11.0-20261204-base-6-g495baa97-x86_64_v3.tar.xz")).hasMatch());
    QVERIFY(!cachyRe.match(QStringLiteral("proton-cachyos-11.0-20261203-slr-x86_64.tar.xz")).hasMatch());
    QVERIFY(!cachyRe.match(QStringLiteral("proton-cachyos-11.0-20261203-slr-x86_64_v3-llvm.tar.xz")).hasMatch());
    QVERIFY(!cachyRe.match(QStringLiteral("proton-cachyos-11.0-20261203-slr-arm64.tar.xz")).hasMatch());
    QVERIFY(!cachyRe.match(QStringLiteral("proton-cachyos-11.0-20261203-slr-x86_64_v3.sha512sum")).hasMatch());

    const auto ge = AppRegistry::findById(QStringLiteral("proton-ge"));
    QVERIFY(ge.has_value());
    const QRegularExpression geRe(ge->assetRegex);
    QVERIFY(geRe.match(QStringLiteral("GE-Proton11-19-x86_64.tar.gz")).hasMatch());
    QVERIFY(!geRe.match(QStringLiteral("GE-Proton11-19-aarch64.tar.gz")).hasMatch());
    QVERIFY(!geRe.match(QStringLiteral("GE-Proton11-19-x86_64.sha512sum")).hasMatch());
}

void TestCore::testAsarReader() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString appDir = tmp.filePath(QStringLiteral("Ferdium"));
    const QString asarPath = QDir(appDir).filePath(QStringLiteral("resources/app.asar"));
    QVERIFY(writeSyntheticAsar(asarPath, R"({"name":"ferdium","version":"7.2.4-nightly.3"})"));

    QString err;
    const auto ver = AsarReader::readVersion(appDir, &err);
    QVERIFY2(ver.has_value(), qPrintable(err));
    QCOMPARE(*ver, QStringLiteral("7.2.4-nightly.3"));
    QVERIFY(Version::isPreReleaseTag(*ver));
}

void TestCore::testAtomAndAssetsParsing() {
    const QByteArray atomXml = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom">
  <entry>
    <title>v3.0.0-beta.3</title>
    <link rel="alternate" type="text/html" href="/Heroic-Games-Launcher/HeroicGamesLauncher/releases/tag/v3.0.0-beta.3"/>
    <updated>2026-12-14T12:00:00Z</updated>
  </entry>
  <entry>
    <title>v2.22.4</title>
    <link rel="alternate" type="text/html" href="/Heroic-Games-Launcher/HeroicGamesLauncher/releases/tag/v2.22.4"/>
    <updated>2026-12-10T12:00:00Z</updated>
  </entry>
</feed>)XML";

    const QDateTime fakeNow = QDateTime::fromString(QStringLiteral("2026-12-15T12:00:00Z"), Qt::ISODate);
    const RepoReleases parsed = ReleaseFetcher::parseAtomFeed(atomXml, {}, fakeNow);
    QVERIFY(parsed.error.isEmpty());
    QVERIFY(parsed.stable.has_value());
    QVERIFY(parsed.preRelease.has_value());
    QCOMPARE(parsed.stable->tag, QStringLiteral("v2.22.4"));
    QCOMPARE(parsed.stable->ageStr, QStringLiteral("5d"));
    QCOMPARE(parsed.preRelease->tag, QStringLiteral("v3.0.0-beta.3"));
    QCOMPARE(parsed.preRelease->ageStr, QStringLiteral("yesterday"));

    const QByteArray assetsHtml = R"HTML(
<li class="Box-row d-flex">
  <a href="/ferdium/ferdium-app/releases/download/v7.2.3/Ferdium-linux-7.2.3.tar.gz">Ferdium-linux-7.2.3.tar.gz</a>
  <span>sha256:7c7d9cf4c6480000000000000000000000000000000000000000000000001234</span>
</li>)HTML";
    const auto assets = ReleaseFetcher::parseExpandedAssetsHtml(QStringLiteral("ferdium/ferdium-app"), assetsHtml);
    QCOMPARE(assets.size(), 1);
    QCOMPARE(assets[0].fileName, QStringLiteral("Ferdium-linux-7.2.3.tar.gz"));
    QCOMPARE(assets[0].sha256, QStringLiteral("7c7d9cf4c6480000000000000000000000000000000000000000000000001234"));
}

void TestCore::testArchiveExtractorStripAndSecurity() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString goodTar = tmp.filePath(QStringLiteral("good.tar.gz"));
    QVERIFY(writeTarGz(goodTar, {
        {QStringLiteral("Ferdium-linux-7.2.3/"), {}, AE_IFDIR | 0755, {}},
        {QStringLiteral("Ferdium-linux-7.2.3/ferdium"), "#!/bin/sh\necho hi\n", AE_IFREG | 0755, {}},
        {QStringLiteral("Ferdium-linux-7.2.3/resources/"), {}, AE_IFDIR | 0755, {}},
        {QStringLiteral("Ferdium-linux-7.2.3/resources/readme.txt"), "hello", AE_IFREG | 0644, {}},
    }));

    const QString outDir = tmp.filePath(QStringLiteral("out"));
    const ExtractResult goodRes = ArchiveExtractor::extract(goodTar, outDir, true);
    QVERIFY2(goodRes.ok, qPrintable(goodRes.error));
    QCOMPARE(goodRes.strippedPrefix, QStringLiteral("Ferdium-linux-7.2.3"));
    QVERIFY(QFileInfo(QDir(outDir).filePath(QStringLiteral("ferdium"))).isExecutable());
    QVERIFY(QFile::exists(QDir(outDir).filePath(QStringLiteral("resources/readme.txt"))));

    const QString evilTar = tmp.filePath(QStringLiteral("evil.tar.gz"));
    QVERIFY(writeTarGz(evilTar, {
        {QStringLiteral("pkg/../../escape.txt"), "bad", AE_IFREG | 0644, {}},
    }));
    QVERIFY(!ArchiveExtractor::extract(evilTar, tmp.filePath(QStringLiteral("evil_out")), true).ok);

    const QString symTar = tmp.filePath(QStringLiteral("sym.tar.gz"));
    QVERIFY(writeTarGz(symTar, {
        {QStringLiteral("pkg/link"), {}, AE_IFLNK | 0777, QStringLiteral("../../etc/passwd")},
    }));
    QVERIFY(!ArchiveExtractor::extract(symTar, tmp.filePath(QStringLiteral("sym_out")), true).ok);
}

void TestCore::testAtomicSwapAndRollback() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString target = tmp.filePath(QStringLiteral("App"));
    const QString staging = tmp.filePath(QStringLiteral(".App.staging"));

    writeTextFile(QDir(target).filePath(QStringLiteral("ver.txt")), "old");
    writeTextFile(QDir(staging).filePath(QStringLiteral("ver.txt")), "new");

    QString err;
    QVERIFY2(AppManager::swapDirectoriesAtomically(staging, target, &err), qPrintable(err));
    {
        QFile f(QDir(target).filePath(QStringLiteral("ver.txt")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("new"));
    }

    QVERIFY(!AppManager::swapDirectoriesAtomically(tmp.filePath(QStringLiteral("does-not-exist")), target, &err));
    {
        QFile f(QDir(target).filePath(QStringLiteral("ver.txt")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("new"));
    }
}

void TestCore::testDesktopIntegrationInSandbox() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const Paths paths = Paths::fromRoot(tmp.path());
    const auto ferdium = AppRegistry::findById(QStringLiteral("ferdium"));
    QVERIFY(ferdium.has_value());

    QString err;
    QVERIFY2(DesktopIntegration::installDesktopEntry(*ferdium, paths, &err), qPrintable(err));
    QVERIFY2(DesktopIntegration::installIcon(*ferdium, paths, "<svg/>", &err), qPrintable(err));

    const QString desktopPath = paths.desktopFilePath(ferdium->desktop.desktopFileName);
    const QString iconPath = paths.scalableIconPath(ferdium->desktop.iconName);
    QVERIFY(QFile::exists(desktopPath));
    QVERIFY(QFile::exists(iconPath));

    QFile df(desktopPath);
    QVERIFY(df.open(QIODevice::ReadOnly));
    const QString desktopContent = QString::fromUtf8(df.readAll());
    QVERIFY(desktopContent.contains(QStringLiteral("Exec=%1/ferdium %U").arg(paths.appInstallDir(QStringLiteral("Ferdium")))));
    QVERIFY(desktopContent.contains(QStringLiteral("Icon=ferdium")));

    QVERIFY(DesktopIntegration::removeIntegration(*ferdium, paths, &err));
    QVERIFY(!QFile::exists(desktopPath));
    QVERIFY(!QFile::exists(iconPath));
}

void TestCore::testProtonCompatToolIsolation() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const Paths paths = Paths::fromRoot(tmp.path());

    // Unmanaged manually-installed versioned Proton folders must be completely ignored
    const QString unmanagedCachyDir =
        paths.compatToolInstallDir(QStringLiteral("proton-cachyos-11.0-20261203-slr-x86_64_v3"));
    writeTextFile(QDir(unmanagedCachyDir).filePath(QStringLiteral("proton")), "#!/usr/bin/env python3\n");
    writeTextFile(QDir(unmanagedCachyDir).filePath(QStringLiteral("version")), "1797191723 cachyos-11.0-20261203-slr\n");

    const QString unmanagedGeDir = paths.compatToolInstallDir(QStringLiteral("GE-Proton11-18-x86_64"));
    writeTextFile(QDir(unmanagedGeDir).filePath(QStringLiteral("proton")), "#!/usr/bin/env python3\n");
    writeTextFile(QDir(unmanagedGeDir).filePath(QStringLiteral("version")), "1797000000 GE-Proton11-18\n");

    AppManager mgr(paths);
    const AppState* cachy = mgr.stateFor(QStringLiteral("proton-cachyos"));
    const AppState* ge = mgr.stateFor(QStringLiteral("proton-ge"));
    QVERIFY(cachy && !cachy->installed);
    QVERIFY(ge && !ge->installed);
    QCOMPARE(cachy->installPath,
             paths.compatToolInstallDir(QStringLiteral("Proton-CachyOS-Latest-x86_64_v3")));
    QCOMPARE(ge->installPath,
             paths.compatToolInstallDir(QStringLiteral("GE-Proton-Latest")));

    // Install into managed unversioned rolling folders
    const QString managedCachyDir = cachy->installPath;
    writeTextFile(QDir(managedCachyDir).filePath(QStringLiteral("proton")), "#!/usr/bin/env python3\n");
    writeTextFile(QDir(managedCachyDir).filePath(QStringLiteral("version")), "1797450000 cachyos-11.0-20261204-slr\n");

    const QString managedGeDir = ge->installPath;
    writeTextFile(QDir(managedGeDir).filePath(QStringLiteral("proton")), "#!/usr/bin/env python3\n");
    writeTextFile(QDir(managedGeDir).filePath(QStringLiteral("version")), "1797275376 GE-Proton11-19\n");

    // Verify compatibilitytool.vdf patching preserves upstream layout & sets stable key + display_name
    const QByteArray upstreamVdf = R"VDF("compatibilitytools"
{
  "compat_tools"
  {
    "proton-cachyos-11.0-20261204-slr-x86_64_v3" // Internal name of this tool
    {
      // Comment preserved
      "install_path" "."
      "display_name" "proton-cachyos-11.0-20261204-slr-x86_64_v3"
      "from_oslist"  "windows"
      "to_oslist"    "linux"
    }
  }
}
)VDF";
    const QString cachyVdfPath = QDir(managedCachyDir).filePath(QStringLiteral("compatibilitytool.vdf"));
    writeTextFile(cachyVdfPath, upstreamVdf);
    QString vdfErr;
    QVERIFY2(AppManager::patchCompatToolVdf(managedCachyDir,
                                            cachy->spec.compatToolName,
                                            cachy->spec.compatToolDisplayName,
                                            &vdfErr),
             qPrintable(vdfErr));
    {
        QFile f(cachyVdfPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString patched = QString::fromUtf8(f.readAll());
        QVERIFY(patched.contains(QStringLiteral("\"Proton-CachyOS-Latest-x86_64_v3\"")));
        QVERIFY(patched.contains(QStringLiteral("\"display_name\" \"Proton-CachyOS Latest (x86_64-v3)\"")));
        QVERIFY(patched.contains(QStringLiteral("\"install_path\" \".\"")));
        QVERIFY(patched.contains(QStringLiteral("// Comment preserved")));
        QVERIFY(!patched.contains(QStringLiteral("20261204")));
    }

    // Fallback canonical VDF rewrite when existing VDF has unexpected format
    const QString geVdfPath = QDir(managedGeDir).filePath(QStringLiteral("compatibilitytool.vdf"));
    writeTextFile(geVdfPath, "unexpected content");
    QVERIFY2(AppManager::patchCompatToolVdf(managedGeDir,
                                            ge->spec.compatToolName,
                                            ge->spec.compatToolDisplayName,
                                            &vdfErr),
             qPrintable(vdfErr));
    {
        QFile f(geVdfPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString patched = QString::fromUtf8(f.readAll());
        QVERIFY(patched.contains(QStringLiteral("\"GE-Proton-Latest\"")));
        QVERIFY(patched.contains(QStringLiteral("\"display_name\" \"GE-Proton (Latest)\"")));
        QVERIFY(patched.contains(QStringLiteral("\"install_path\" \".\"")));
    }

    mgr.refreshLocalStates();
    cachy = mgr.stateFor(QStringLiteral("proton-cachyos"));
    ge = mgr.stateFor(QStringLiteral("proton-ge"));
    QVERIFY(cachy->installed);
    QCOMPARE(cachy->installedVersion, QStringLiteral("cachyos-11.0-20261204-slr"));
    QVERIFY(!cachy->installedIsPreRelease);
    QVERIFY(ge->installed);
    QCOMPARE(ge->installedVersion, QStringLiteral("GE-Proton11-19"));
    QVERIFY(!ge->installedIsPreRelease);

    // Uninstalling proton-cachyos must remove ONLY the managed unversioned folder and keep unmanaged folders + GE
    mgr.uninstallApp(QStringLiteral("proton-cachyos"));
    QVERIFY(!QDir(managedCachyDir).exists());
    QVERIFY(QDir(unmanagedCachyDir).exists());
    QVERIFY(QDir(unmanagedGeDir).exists());
    QVERIFY(QDir(managedGeDir).exists());
}

void TestCore::testCleanAppAndSelfAssetRegex() {
    // 1. Self asset regex
    const auto selfSpec = AppRegistry::findById(QStringLiteral("frog-tarball"));
    QVERIFY(selfSpec.has_value());
    QVERIFY(selfSpec->isSelfApp);
    const QRegularExpression selfRe(selfSpec->assetRegex);
    QVERIFY(selfRe.match(QStringLiteral("frog-tarball-0.1.0-linux-x86_64.tar.gz")).hasMatch());
    QVERIFY(selfRe.match(QStringLiteral("frog-tarball-0.2.0-rc.1-linux-x86_64.tar.gz")).hasMatch());
    QVERIFY(!selfRe.match(QStringLiteral("frog-tarball-0.1.0-linux-x86_64.tar.gz.sha256")).hasMatch());

    // 2. Clean wipe for Heroic in isolated sandbox
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const Paths paths = Paths::fromRoot(tmp.path());

    const auto heroic = AppRegistry::findById(QStringLiteral("heroic"));
    QVERIFY(heroic.has_value());

    const QString installDir = paths.appInstallDir(heroic->installFolder);
    const QString cfgDir = QDir(paths.configBaseDir).filePath(QStringLiteral("heroic"));
    const QString cacheDir = QDir(paths.cacheBaseDir).filePath(QStringLiteral("heroic_gogdl"));
    const QString stateDir = QDir(paths.stateBaseDir).filePath(QStringLiteral("Heroic"));
    const QString unrelatedDir = QDir(paths.configBaseDir).filePath(QStringLiteral("keep-me"));

    writeTextFile(QDir(installDir).filePath(QStringLiteral("heroic")), "#!/bin/sh\n");
    writeTextFile(QDir(cfgDir).filePath(QStringLiteral("config.json")), "{}");
    writeTextFile(QDir(cacheDir).filePath(QStringLiteral("cache.bin")), "x");
    writeTextFile(QDir(stateDir).filePath(QStringLiteral("state.log")), "y");
    writeTextFile(QDir(unrelatedDir).filePath(QStringLiteral("ok.txt")), "keep");
    QVERIFY(DesktopIntegration::installDesktopEntry(*heroic, paths));
    QVERIFY(DesktopIntegration::installIcon(*heroic, paths, "<svg/>"));

    AppManager mgr(paths);
    const QStringList targets = mgr.collectCleanTargets(QStringLiteral("heroic"));
    QCOMPARE(targets.size(), 6); // installDir, desktop, icon, config, cache, state

    mgr.cleanApp(QStringLiteral("heroic"));
    QVERIFY(!QDir(installDir).exists());
    QVERIFY(!QDir(cfgDir).exists());
    QVERIFY(!QDir(cacheDir).exists());
    QVERIFY(!QDir(stateDir).exists());
    QVERIFY(!QFile::exists(paths.desktopFilePath(heroic->desktop.desktopFileName)));
    QVERIFY(!QFile::exists(paths.scalableIconPath(heroic->desktop.iconName)));
    QVERIFY(QDir(unrelatedDir).exists());
}

void TestCore::testTeamsForLinuxAndRecreateIntegration() {
    // 1. Registry spec & x86_64 asset regex
    const auto teams = AppRegistry::findById(QStringLiteral("teams-for-linux"));
    QVERIFY(teams.has_value());
    QCOMPARE(teams->kind, AppKind::DesktopApp);
    QCOMPARE(teams->installFolder, QStringLiteral("TeamsForLinux"));
    QCOMPARE(teams->binaryRelPath, QStringLiteral("teams-for-linux"));
    QVERIFY(teams->useLatestRedirectForStable);
    QVERIFY(!teams->trackPreReleases);
    QVERIFY(DesktopIntegration::isPngIcon(*teams));

    const QRegularExpression re(teams->assetRegex);
    QVERIFY(re.match(QStringLiteral("teams-for-linux-2.35.0.tar.gz")).hasMatch());
    QVERIFY(!re.match(QStringLiteral("teams-for-linux-2.35.0-arm64.tar.gz")).hasMatch());
    QVERIFY(!re.match(QStringLiteral("teams-for-linux_2.35.0_amd64.deb")).hasMatch());
    QVERIFY(!re.match(QStringLiteral("teams-for-linux-2.35.0.AppImage")).hasMatch());

    // 2. Integration status check + recreateIntegration (with PNG icon in sandbox)
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const Paths paths = Paths::fromRoot(tmp.path());

    const QString installDir = paths.appInstallDir(teams->installFolder);
    writeTextFile(QDir(installDir).filePath(teams->binaryRelPath), "#!/bin/sh\n");
    QVERIFY(writeSyntheticAsar(
        QDir(installDir).filePath(QStringLiteral("resources/app.asar")),
        R"({"name":"teams-for-linux","version":"2.35.0"})"));

    // Seed cached PNG icon (minimal valid PNG header) so recreateIntegration runs offline
    const QByteArray fakePng("\x89PNG\r\n\x1a\nFAKEPNGDATA", 19);
    writeTextFile(QDir(paths.cachedCardIconDir()).filePath(QStringLiteral("teams-for-linux.png")),
                  fakePng);

    AppManager mgr(paths);
    const AppState* st = mgr.stateFor(QStringLiteral("teams-for-linux"));
    QVERIFY(st && st->installed);
    QCOMPARE(st->installedVersion, QStringLiteral("2.35.0"));
    QVERIFY(st->integration.applicable);
    QVERIFY(!st->integration.isComplete());
    QVERIFY(!st->integration.desktopEntryExists);
    QVERIFY(!st->integration.iconExists);
    QVERIFY(st->canRecreateIntegration());

    // Recreate desktop integration
    mgr.recreateIntegration(QStringLiteral("teams-for-linux"));
    st = mgr.stateFor(QStringLiteral("teams-for-linux"));
    QVERIFY(st->integration.isComplete());
    QVERIFY(st->integration.desktopEntryExists);
    QVERIFY(st->integration.desktopEntryValid);
    QVERIFY(st->integration.iconExists);

    const QString desktopPath = paths.desktopFilePath(teams->desktop.desktopFileName);
    const QString pngPath = paths.pngIconPath(teams->desktop.iconName);
    QVERIFY(QFile::exists(desktopPath));
    QVERIFY(QFile::exists(pngPath));

    // Break Exec= path and verify checkStatus catches outdated desktop entry
    writeTextFile(desktopPath, "[Desktop Entry]\nName=Teams for Linux\nExec=/old/path/teams-for-linux %U\n");
    const IntegrationStatus broken = DesktopIntegration::checkStatus(*teams, paths);
    QVERIFY(broken.desktopEntryExists);
    QVERIFY(!broken.desktopEntryValid);
    QVERIFY(!broken.isComplete());

    // Repair it again via recreateIntegration
    mgr.recreateIntegration(QStringLiteral("teams-for-linux"));
    st = mgr.stateFor(QStringLiteral("teams-for-linux"));
    QVERIFY(st->integration.desktopEntryValid);
    QVERIFY(st->integration.isComplete());

    // Clean targets must include PNG icon + .desktop + install dir + config
    writeTextFile(QDir(paths.configBaseDir).filePath(QStringLiteral("teams-for-linux/config.json")), "{}");
    const QStringList cleanTargets = mgr.collectCleanTargets(QStringLiteral("teams-for-linux"));
    QVERIFY(cleanTargets.contains(installDir));
    QVERIFY(cleanTargets.contains(desktopPath));
    QVERIFY(cleanTargets.contains(pngPath));
}

void TestCore::testReleaseFetcherSkipsUnreleasedTagsAndVerifiesAssets() {
    // 1. parseLatestRedirectHtml strips query params / trailing slashes cleanly
    const auto parsedLatest = ReleaseFetcher::parseLatestRedirectHtml(
        QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261203-slr/?ref=latest"),
        R"HTML(<relative-time datetime="2026-12-13T20:00:07Z">Dec 13</relative-time>)HTML",
        QDateTime::fromString(QStringLiteral("2026-12-16T21:00:00Z"), Qt::ISODate));
    QVERIFY(parsedLatest.has_value());
    QCOMPARE(parsedLatest->tag, QStringLiteral("cachyos-11.0-20261203-slr"));
    QCOMPARE(parsedLatest->ageStr, QStringLiteral("3d"));

    // 2. hasMatchingAsset checks regex against parsed assets
    const auto cachy = AppRegistry::findById(QStringLiteral("proton-cachyos"));
    QVERIFY(cachy.has_value());
    QVERIFY(cachy->useLatestRedirectForStable);
    QVERIFY(!ReleaseFetcher::hasMatchingAsset({}, cachy->assetRegex));
    QVERIFY(!ReleaseFetcher::hasMatchingAsset(
        {ReleaseAsset{QStringLiteral("proton-cachyos-11.0-20261204-slr-arm64.tar.xz"), {}, {}}},
        cachy->assetRegex));
    QVERIFY(ReleaseFetcher::hasMatchingAsset(
        {ReleaseAsset{QStringLiteral("proton-cachyos-11.0-20261203-slr-x86_64_v3.tar.xz"), {}, {}}},
        cachy->assetRegex));

    const QByteArray cachyAtomWithUnreleasedTag = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom">
  <entry>
    <title>Snapshot 11.0-20261206-nightly</title>
    <link rel="alternate" href="/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261206-nightly"/>
    <updated>2026-12-16T19:00:00Z</updated>
  </entry>
  <entry>
    <title>Snapshot 11.0-20261205-nightly</title>
    <link rel="alternate" href="/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261205-nightly"/>
    <updated>2026-12-16T16:26:13Z</updated>
  </entry>
  <entry>
    <title>cachyos-11.0-20261204-slr: * Proton (SLR and Native)</title>
    <link rel="alternate" href="/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261204-slr"/>
    <updated>2026-12-16T18:45:55Z</updated>
  </entry>
  <entry>
    <title>cachyos-11.0-20261204-native</title>
    <link rel="alternate" href="/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261204-native"/>
    <updated>2026-12-16T18:48:29Z</updated>
  </entry>
  <entry>
    <title>cachyos-11.0-20261203-slr</title>
    <link rel="alternate" href="/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261203-slr"/>
    <updated>2026-12-13T20:00:52Z</updated>
  </entry>
</feed>)XML";

    const QByteArray emptySourceOnlyAssets = R"HTML(
<li class="Box-row"><a href="/CachyOS/proton-cachyos/archive/refs/tags/cachyos-11.0-20261204-slr.tar.gz">Source code</a></li>)HTML";
    const QByteArray arm64OnlyAssets = R"HTML(
<li class="Box-row"><a href="/CachyOS/proton-cachyos/releases/download/cachyos-11.0-20261204-slr/proton-cachyos-11.0-20261204-slr-arm64.tar.xz">arm64</a></li>)HTML";
    const QByteArray valid20261203Assets = R"HTML(
<li class="Box-row"><a href="/CachyOS/proton-cachyos/releases/download/cachyos-11.0-20261203-slr/proton-cachyos-11.0-20261203-slr-x86_64_v3.tar.xz">v3</a></li>)HTML";
    const QByteArray valid20261205NightlyAssets = R"HTML(
<li class="Box-row"><a href="/CachyOS/proton-cachyos/releases/download/cachyos-11.0-20261205-nightly/proton-cachyos-11.0-20261205-base-1-gf629667a-x86_64_v3.tar.xz">nightly v3</a></li>)HTML";

    auto runFetch = [](MockNetworkAccessManager& nam, const QString& repo, const TagFilter& filter) {
        ReleaseFetcher fetcher(&nam);
        RepoReleases out;
        QEventLoop loop;
        fetcher.fetchRepoReleases(repo, filter, [&](RepoReleases res) {
            out = std::move(res);
            loop.quit();
        });
        loop.exec();
        return out;
    };

    const TagFilter cachyFilter{
        cachy->stableTagRegex,
        cachy->preReleaseTagRegex,
        cachy->assetRegex,
        cachy->trackPreReleases,
        cachy->useLatestRedirectForStable,
        cachy->allowAtomStableFallback,
    };

    auto makeOk = [](const QByteArray& body, const QUrl& effectiveUrl = {}) {
        MockHttpResponse resp;
        resp.effectiveUrl = effectiveUrl;
        resp.body = body;
        return resp;
    };

    // 3. Exact Proton-CachyOS live scenario:
    //    - /releases/latest points to 20261203-slr (with valid v3 tarball)
    //    - releases.atom contains unreleased tag 20261204-slr (no assets) and in-progress 20261206-nightly (no assets)
    {
        MockNetworkAccessManager nam;
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/latest"),
            makeOk(R"HTML(<relative-time datetime="2026-12-13T20:00:07Z">Dec 13</relative-time>)HTML",
                   QUrl(QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261203-slr"))));
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases.atom"),
            makeOk(cachyAtomWithUnreleasedTag));
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/expanded_assets/cachyos-11.0-20261203-slr"),
            makeOk(valid20261203Assets));
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/expanded_assets/cachyos-11.0-20261204-slr"),
            makeOk(emptySourceOnlyAssets));
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/expanded_assets/cachyos-11.0-20261206-nightly"),
            makeOk(emptySourceOnlyAssets));
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/expanded_assets/cachyos-11.0-20261205-nightly"),
            makeOk(valid20261205NightlyAssets));

        const RepoReleases res = runFetch(nam, cachy->githubRepo, cachyFilter);
        QVERIFY2(res.error.isEmpty(), qPrintable(res.error));
        QVERIFY(res.stable.has_value());
        QCOMPARE(res.stable->tag, QStringLiteral("cachyos-11.0-20261203-slr"));
        QVERIFY(res.preRelease.has_value());
        QCOMPARE(res.preRelease->tag, QStringLiteral("cachyos-11.0-20261205-nightly"));
        // 20261204-slr should never even have been queried because /releases/latest succeeded
        QVERIFY(!nam.requestedUrls.contains(QStringLiteral(
            "https://github.com/CachyOS/proton-cachyos/releases/expanded_assets/cachyos-11.0-20261204-slr")));
    }

    // 4. Fallback scenario: /releases/latest was published early with only arm64 (no x86_64_v3 yet)
    //    -> must skip 20261204-slr and fall back to 20261203-slr from releases.atom
    {
        MockNetworkAccessManager nam;
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/latest"),
            makeOk(R"HTML(<relative-time datetime="2026-12-16T18:45:55Z">Dec 16</relative-time>)HTML",
                   QUrl(QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/tag/cachyos-11.0-20261204-slr"))));
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases.atom"),
            makeOk(cachyAtomWithUnreleasedTag));
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/expanded_assets/cachyos-11.0-20261204-slr"),
            makeOk(arm64OnlyAssets));
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/expanded_assets/cachyos-11.0-20261203-slr"),
            makeOk(valid20261203Assets));
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/expanded_assets/cachyos-11.0-20261206-nightly"),
            makeOk(emptySourceOnlyAssets));
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/expanded_assets/cachyos-11.0-20261205-nightly"),
            makeOk(valid20261205NightlyAssets));

        const RepoReleases res = runFetch(nam, cachy->githubRepo, cachyFilter);
        QVERIFY2(res.error.isEmpty(), qPrintable(res.error));
        QVERIFY(res.stable.has_value());
        QCOMPARE(res.stable->tag, QStringLiteral("cachyos-11.0-20261203-slr"));
        QVERIFY(res.preRelease.has_value());
        QCOMPARE(res.preRelease->tag, QStringLiteral("cachyos-11.0-20261205-nightly"));
    }

    // 5. Teams for Linux strict latest mode: never queries releases.atom even if latest lacks x86_64 asset
    {
        const auto teams = AppRegistry::findById(QStringLiteral("teams-for-linux"));
        QVERIFY(teams.has_value());
        QVERIFY(!teams->allowAtomStableFallback);

        const TagFilter teamsFilter{
            teams->stableTagRegex,
            teams->preReleaseTagRegex,
            teams->assetRegex,
            teams->trackPreReleases,
            teams->useLatestRedirectForStable,
            teams->allowAtomStableFallback,
        };

        MockNetworkAccessManager nam;
        nam.routes.insert(
            QStringLiteral("https://github.com/IsmaelMartinez/teams-for-linux/releases/latest"),
            makeOk(R"HTML(<relative-time datetime="2026-12-16T10:00:00Z">Dec 16</relative-time>)HTML",
                   QUrl(QStringLiteral("https://github.com/IsmaelMartinez/teams-for-linux/releases/tag/v2.36.0"))));
        nam.routes.insert(
            QStringLiteral("https://github.com/IsmaelMartinez/teams-for-linux/releases/expanded_assets/v2.36.0"),
            makeOk(R"HTML(<li class="Box-row"><a href="/IsmaelMartinez/teams-for-linux/releases/download/v2.36.0/teams-for-linux-2.36.0-arm64.tar.gz">arm64</a></li>)HTML"));

        const RepoReleases res = runFetch(nam, teams->githubRepo, teamsFilter);
        QVERIFY(res.error.isEmpty());
        QVERIFY(!res.stable.has_value());
        QVERIFY(!nam.requestedUrls.contains(
            QStringLiteral("https://github.com/IsmaelMartinez/teams-for-linux/releases.atom")));
    }

    // 6. Network outage reports an error cleanly
    {
        MockNetworkAccessManager nam;
        MockHttpResponse netErr;
        netErr.httpStatus = 0;
        netErr.error = QNetworkReply::HostNotFoundError;
        netErr.errorString = QStringLiteral("Host github.com not found");
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases/latest"), netErr);
        nam.routes.insert(
            QStringLiteral("https://github.com/CachyOS/proton-cachyos/releases.atom"), netErr);

        const RepoReleases res = runFetch(nam, cachy->githubRepo, cachyFilter);
        QVERIFY(!res.stable.has_value());
        QVERIFY(!res.preRelease.has_value());
        QVERIFY(!res.error.isEmpty());
    }
}

void TestCore::testDependencyChecker() {
    // 1. Pure parser tests: healthy glibc output
    {
        const QString okOut = QStringLiteral(
            "\tlinux-vdso.so.1 (0x00007fff12340000)\n"
            "\tlibQt6Widgets.so.6 => /usr/lib64/libQt6Widgets.so.6 (0x00007f0000000000)\n"
            "\tlibc.so.6 => /usr/lib64/libc.so.6 (0x00007f0000100000)\n"
            "\t/lib64/ld-linux-x86-64.so.2 (0x00007f0000200000)\n");
        const auto res = DependencyChecker::parseLddOutput(okOut, QString());
        QVERIFY(res.checked);
        QVERIFY(!res.hasIssues());
    }

    // 2. Pure parser tests: glibc missing libs + bundled suppression + allowlist + deduplication
    {
        const QString out = QStringLiteral(
            "\tlibnss3.so => not found\n"
            "\tlibffmpeg.so => not found\n"
            "\tliboptional.so.1 => not found\n"
            "\tlibasound.so.2 => not found\n"
            "\tlibnss3.so => not found\n"
            "\tlibc.so.6 => /usr/lib64/libc.so.6 (0x00007f0000100000)\n");
        const auto res = DependencyChecker::parseLddOutput(
            out,
            QString(),
            {QStringLiteral("libffmpeg.so")},
            {QStringLiteral("liboptional.so.1")});
        QVERIFY(res.checked);
        QVERIFY(res.hasIssues());
        QCOMPARE(res.missingLibraries, QStringList({QStringLiteral("libnss3.so"), QStringLiteral("libasound.so.2")}));
        QVERIFY(res.missingSymbolVersions.isEmpty());
    }

    // 3. Pure parser tests: glibc/libstdc++ symbol version mismatches + musl + early loader errors
    {
        const QString stdoutText = QStringLiteral(
            "./frog-tarball: /usr/lib64/libc.so.6: version `GLIBC_2.40' not found (required by ./frog-tarball)\n"
            "\tlibc.so.6 => /usr/lib64/libc.so.6 (0x00007f0000100000)\n");
        const QString stderrText = QStringLiteral(
            "./frog-tarball: /usr/lib64/libstdc++.so.6: version 'GLIBCXX_3.4.33' not found (required by ./frog-tarball)\n"
            "Error loading shared library libmusl_dep.so.1: No such file or directory (needed by ./app)\n"
            "./app: error while loading shared libraries: libearly.so.2: cannot open shared object file\n");
        const auto res = DependencyChecker::parseLddOutput(stdoutText, stderrText);
        QVERIFY(res.hasIssues());
        QCOMPARE(res.missingLibraries, QStringList({QStringLiteral("libmusl_dep.so.1"), QStringLiteral("libearly.so.2")}));
        QCOMPARE(res.missingSymbolVersions,
                 QStringList({QStringLiteral("libc.so.6 (GLIBC_2.40)"),
                              QStringLiteral("libstdc++.so.6 (GLIBCXX_3.4.33)")}));
    }

    // 4. Non-ELF script & bundled library collection depth check
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString scriptPath = tmp.filePath(QStringLiteral("launcher.sh"));
    writeTextFile(scriptPath, "#!/bin/sh\necho hi\n");
    QVERIFY(!DependencyChecker::isElfFile(scriptPath));
    QVERIFY(!DependencyChecker::isElfFile(tmp.filePath(QStringLiteral("does-not-exist"))));
    {
        const auto res = DependencyChecker::checkBinary(scriptPath);
        QVERIFY(!res.checked);
        QVERIFY(res.skippedNotElf);
        QVERIFY(!res.hasIssues());
    }

    const QString bundleDir = tmp.filePath(QStringLiteral("bundled_app"));
    writeTextFile(QDir(bundleDir).filePath(QStringLiteral("libroot.so")), "x");
    writeTextFile(QDir(bundleDir).filePath(QStringLiteral("lib/libsub.so.1")), "x");
    writeTextFile(QDir(bundleDir).filePath(QStringLiteral("usr/lib/libdepth2.so.2")), "x");
    writeTextFile(QDir(bundleDir).filePath(QStringLiteral("a/b/c/libtoo_deep.so")), "x");
    writeTextFile(QDir(bundleDir).filePath(QStringLiteral("readme.txt")), "x");
    const QStringList bundled = DependencyChecker::collectBundledLibraryNames(bundleDir);
    QVERIFY(bundled.contains(QStringLiteral("libroot.so")));
    QVERIFY(bundled.contains(QStringLiteral("libsub.so.1")));
    QVERIFY(bundled.contains(QStringLiteral("libdepth2.so.2")));
    QVERIFY(!bundled.contains(QStringLiteral("libtoo_deep.so")));
    QVERIFY(!bundled.contains(QStringLiteral("readme.txt")));

    // 5. Real healthy ELF check (test_core executable itself)
    const QString selfTestBin = QCoreApplication::applicationFilePath();
    QVERIFY(DependencyChecker::isElfFile(selfTestBin));
    {
        const auto res = DependencyChecker::checkBinary(selfTestBin);
        if (res.lddAvailable) {
            QVERIFY(res.checked);
            QVERIFY(!res.skippedNotElf);
            QVERIFY2(!res.hasIssues(), qPrintable(res.summaryText()));
        }
    }

    // 6. Real compiled broken ELF tests (missing library, bundled suppression, symbol version mismatch,
    //    and async AppManager::checkDependencies integration)
    const QString gccExe = QStandardPaths::findExecutable(QStringLiteral("gcc"));
    const QString lddExe = QStandardPaths::findExecutable(QStringLiteral("ldd"));
    if (!gccExe.isEmpty() && !lddExe.isEmpty()) {
        auto runGcc = [&](const QStringList& args) -> bool {
            QProcess p;
            p.start(gccExe, args);
            return p.waitForFinished(10000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
        };

        // 6a. Real ELF linking against a missing shared library
        const QString buildDir = tmp.filePath(QStringLiteral("elf_build"));
        QDir().mkpath(buildDir);
        writeTextFile(QDir(buildDir).filePath(QStringLiteral("dummy.c")), "void frog_dummy(void) {}\n");
        writeTextFile(QDir(buildDir).filePath(QStringLiteral("main.c")),
                      "void frog_dummy(void); int main(void) { frog_dummy(); return 0; }\n");

        const QString fakeLibPath = QDir(buildDir).filePath(QStringLiteral("libfrog_missing_test.so.1"));
        const QString brokenBin = QDir(buildDir).filePath(QStringLiteral("broken_bin"));
        QVERIFY(runGcc({QStringLiteral("-shared"), QStringLiteral("-fPIC"),
                        QStringLiteral("-Wl,-soname,libfrog_missing_test.so.1"),
                        QDir(buildDir).filePath(QStringLiteral("dummy.c")),
                        QStringLiteral("-o"), fakeLibPath}));
        QVERIFY(runGcc({QDir(buildDir).filePath(QStringLiteral("main.c")),
                        QStringLiteral("-L") + buildDir,
                        QStringLiteral("-l:libfrog_missing_test.so.1"),
                        QStringLiteral("-o"), brokenBin}));
        QVERIFY(QFile::remove(fakeLibPath));

        const auto missingRes = DependencyChecker::checkBinary(brokenBin, buildDir);
        QVERIFY(missingRes.checked);
        QVERIFY(missingRes.hasIssues());
        QCOMPARE(missingRes.missingLibraries, QStringList({QStringLiteral("libfrog_missing_test.so.1")}));

        // Allowlist suppresses the missing library
        const auto ignoredRes = DependencyChecker::checkBinary(
            brokenBin, buildDir, {QStringLiteral("libfrog_missing_test.so.1")});
        QVERIFY(ignoredRes.checked);
        QVERIFY(!ignoredRes.hasIssues());

        // Bundled .so inside installDir/lib suppresses false positives
        const QString bundledLibPath = QDir(buildDir).filePath(QStringLiteral("lib/libfrog_missing_test.so.1"));
        writeTextFile(bundledLibPath, "stub");
        const auto bundledRes = DependencyChecker::checkBinary(brokenBin, buildDir);
        QVERIFY(bundledRes.checked);
        QVERIFY(!bundledRes.hasIssues());
        QVERIFY(QFile::remove(bundledLibPath));

        // 6b. Real ELF with a missing symbol version (analogous to GLIBC_2.40 not found)
        const QString verDir = tmp.filePath(QStringLiteral("elf_ver"));
        QDir().mkpath(verDir);
        writeTextFile(QDir(verDir).filePath(QStringLiteral("v2.map")),
                      "FROG_2.0 { global: sym_v2; local: *; };\n");
        writeTextFile(QDir(verDir).filePath(QStringLiteral("v1.map")),
                      "FROG_1.0 { global: sym_v1; local: *; };\n");
        writeTextFile(QDir(verDir).filePath(QStringLiteral("lib_v2.c")),
                      "void sym_v1(void) {}\nvoid sym_v2(void) {}\n");
        writeTextFile(QDir(verDir).filePath(QStringLiteral("lib_v1.c")),
                      "void sym_v1(void) {}\n");
        writeTextFile(QDir(verDir).filePath(QStringLiteral("app.c")),
                      "void sym_v2(void); int main(void) { sym_v2(); return 0; }\n");

        const QString verLibPath = QDir(verDir).filePath(QStringLiteral("libfrog_ver_test.so.1"));
        const QString verBin = QDir(verDir).filePath(QStringLiteral("ver_app"));
        QVERIFY(runGcc({QStringLiteral("-shared"), QStringLiteral("-fPIC"),
                        QStringLiteral("-Wl,--version-script=") + QDir(verDir).filePath(QStringLiteral("v2.map")),
                        QStringLiteral("-Wl,-soname,libfrog_ver_test.so.1"),
                        QDir(verDir).filePath(QStringLiteral("lib_v2.c")),
                        QStringLiteral("-o"), verLibPath}));
        QVERIFY(runGcc({QDir(verDir).filePath(QStringLiteral("app.c")),
                        QStringLiteral("-L") + verDir,
                        QStringLiteral("-l:libfrog_ver_test.so.1"),
                        QStringLiteral("-Wl,-rpath,$ORIGIN"),
                        QStringLiteral("-o"), verBin}));
        // Downgrade library so FROG_2.0 symbol version is missing
        QVERIFY(runGcc({QStringLiteral("-shared"), QStringLiteral("-fPIC"),
                        QStringLiteral("-Wl,--version-script=") + QDir(verDir).filePath(QStringLiteral("v1.map")),
                        QStringLiteral("-Wl,-soname,libfrog_ver_test.so.1"),
                        QDir(verDir).filePath(QStringLiteral("lib_v1.c")),
                        QStringLiteral("-o"), verLibPath}));

        const auto verRes = DependencyChecker::checkBinary(verBin);
        QVERIFY(verRes.checked);
        QVERIFY(verRes.hasIssues());
        QVERIFY(verRes.missingSymbolVersions.contains(QStringLiteral("libfrog_ver_test.so.1 (FROG_2.0)")));

        // 6c. End-to-end async AppManager::checkDependencies() + Proton skip + uninstall clear
        const Paths sandboxPaths = Paths::fromRoot(tmp.filePath(QStringLiteral("sandbox")));
        const QString ferdiumDir = sandboxPaths.appInstallDir(QStringLiteral("Ferdium"));
        QDir().mkpath(ferdiumDir);
        QVERIFY(QFile::copy(brokenBin, QDir(ferdiumDir).filePath(QStringLiteral("ferdium"))));
        QVERIFY(writeSyntheticAsar(
            QDir(ferdiumDir).filePath(QStringLiteral("resources/app.asar")),
            R"({"name":"ferdium","version":"7.2.3"})"));

        const QString cachyDir = sandboxPaths.compatToolInstallDir(
            QStringLiteral("Proton-CachyOS-Latest-x86_64_v3"));
        writeTextFile(QDir(cachyDir).filePath(QStringLiteral("proton")), "#!/usr/bin/env python3\n");
        writeTextFile(QDir(cachyDir).filePath(QStringLiteral("version")), "1797450000 cachyos-11.0-20261204-slr\n");

        AppManager mgr(sandboxPaths);
        const AppState* ferd = mgr.stateFor(QStringLiteral("ferdium"));
        const AppState* cachy = mgr.stateFor(QStringLiteral("proton-cachyos"));
        QVERIFY(ferd && ferd->installed && ferd->canCheckDependencies());
        QVERIFY(cachy && cachy->installed && !cachy->canCheckDependencies());

        QEventLoop loop;
        QObject::connect(&mgr, &AppManager::appStateChanged, &loop, [&](const QString& id) {
            if (id == QStringLiteral("ferdium")) {
                if (const AppState* s = mgr.stateFor(id); s && !s->depChecking && s->depCheck.checked) {
                    loop.quit();
                }
            }
        });
        QTimer::singleShot(10000, &loop, &QEventLoop::quit);
        mgr.checkDependencies(QStringLiteral("ferdium"), true);
        loop.exec();

        ferd = mgr.stateFor(QStringLiteral("ferdium"));
        QVERIFY(ferd->depCheck.checked);
        QVERIFY(ferd->depCheck.hasIssues());
        QCOMPARE(ferd->depCheck.missingLibraries, QStringList({QStringLiteral("libfrog_missing_test.so.1")}));

        // Uninstalling must clear dependency warning state
        mgr.uninstallApp(QStringLiteral("ferdium"));
        ferd = mgr.stateFor(QStringLiteral("ferdium"));
        QVERIFY(!ferd->installed);
        QVERIFY(!ferd->depCheck.hasIssues());
    }
}

void TestCore::testCompatVdfCheckEnvExecAndOrphanPruning() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const Paths paths = Paths::fromRoot(tmp.path());

    // 1. DesktopIntegration::checkStatus accepts custom `env VAR=1 <execPath>` wrappers
    //    without marking up-to-date metadata as outdated, and flags outdated Comment= / icon formats.
    const auto ferdium = AppRegistry::findById(QStringLiteral("ferdium"));
    QVERIFY(ferdium.has_value());
    const QString execPath = QDir(paths.appInstallDir(ferdium->installFolder)).filePath(ferdium->binaryRelPath);
    const QString desktopPath = paths.desktopFilePath(ferdium->desktop.desktopFileName);
    QString envDesktop = DesktopIntegration::renderDesktopEntry(*ferdium, paths);
    envDesktop.replace(QStringLiteral("Exec=") + execPath,
                       QStringLiteral("Exec=env ELECTRON_OZONE_PLATFORM_HINT=auto ") + execPath);
    writeTextFile(desktopPath, envDesktop.toUtf8());
    QVERIFY(DesktopIntegration::installIcon(*ferdium, paths, "<svg/>"));
    const IntegrationStatus envStatus = DesktopIntegration::checkStatus(*ferdium, paths);
    QVERIFY(envStatus.desktopEntryExists);
    QVERIFY(envStatus.desktopEntryValid);
    QVERIFY(!envStatus.desktopEntryOutdated);
    QVERIFY(!envStatus.isOutdated());

    // Outdated Comment= in .desktop must be flagged as outdated (while still valid/complete)
    QString oldCommentDesktop = DesktopIntegration::renderDesktopEntry(*ferdium, paths);
    oldCommentDesktop.replace(ferdium->desktop.comment, QStringLiteral("Old legacy comment"));
    writeTextFile(desktopPath, oldCommentDesktop.toUtf8());
    const IntegrationStatus outdatedMeta = DesktopIntegration::checkStatus(*ferdium, paths);
    QVERIFY(outdatedMeta.isComplete());
    QVERIFY(outdatedMeta.desktopEntryOutdated);
    QVERIFY(outdatedMeta.isOutdated());
    QVERIFY(outdatedMeta.needsAttention());

    // Outdated icon format (e.g. .svg when .png expected for Teams for Linux) must set iconOutdated
    const auto teams = AppRegistry::findById(QStringLiteral("teams-for-linux"));
    QVERIFY(teams.has_value());
    QVERIFY(DesktopIntegration::installDesktopEntry(*teams, paths));
    writeTextFile(paths.scalableIconPath(teams->desktop.iconName), "<svg/>");
    const IntegrationStatus outdatedIcon = DesktopIntegration::checkStatus(*teams, paths);
    QVERIFY(outdatedIcon.isComplete());
    QVERIFY(outdatedIcon.iconExists);
    QVERIFY(outdatedIcon.iconOutdated);
    QVERIFY(outdatedIcon.isOutdated());

    // 2. Steam Proton VDF integrity detection + repair + hidden redundant Clean action
    const auto ge = AppRegistry::findById(QStringLiteral("proton-ge"));
    QVERIFY(ge.has_value());
    const QString geDir = paths.compatToolInstallDir(ge->installFolder);
    writeTextFile(QDir(geDir).filePath(QStringLiteral("proton")), "#!/usr/bin/env python3\n");
    writeTextFile(QDir(geDir).filePath(QStringLiteral("version")), "1797275376 GE-Proton11-19\n");
    writeTextFile(QDir(geDir).filePath(QStringLiteral("compatibilitytool.vdf")), "broken vdf\n");

    // Seed an orphaned staging dir from a dead PID (99999999)
    const QString orphanDir = QDir(paths.appsDir).filePath(QStringLiteral(".ferdium.staging.99999999"));
    writeTextFile(QDir(orphanDir).filePath(QStringLiteral("junk.txt")), "stale");
    QVERIFY(QDir(orphanDir).exists());

    AppManager mgr(paths);
    // Orphan dir from dead PID should be pruned at startup
    QVERIFY(!QDir(orphanDir).exists());

    const AppState* geState = mgr.stateFor(QStringLiteral("proton-ge"));
    QVERIFY(geState && geState->installed);
    QVERIFY(!geState->compatVdfValid);
    QVERIFY(geState->canRepairCompatVdf());
    // Proton has empty CleanSpec -> no redundant "Remove App & Data..." distinct from Uninstall
    QVERIFY(!geState->hasDistinctCleanAction());

    mgr.repairCompatToolVdf(QStringLiteral("proton-ge"));
    geState = mgr.stateFor(QStringLiteral("proton-ge"));
    QVERIFY(geState->compatVdfValid);
    QVERIFY(AppManager::checkCompatToolVdf(geDir, ge->compatToolName, ge->compatToolDisplayName));
}

QTEST_MAIN(TestCore)
#include "test_core.moc"
