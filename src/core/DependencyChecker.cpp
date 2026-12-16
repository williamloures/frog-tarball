#include "core/DependencyChecker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

namespace tu {

namespace {

constexpr int kLddTimeoutMs = 5000;

void collectSoNamesInDir(const QString& dirPath, int depth, QSet<QString>& out) {
    if (depth > 2 || dirPath.isEmpty()) {
        return;
    }
    const QDir dir(dirPath);
    if (!dir.exists()) {
        return;
    }

    const QFileInfoList entries =
        dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable);
    for (const QFileInfo& fi : entries) {
        const QString name = fi.fileName();
        if (fi.isFile() || fi.isSymLink()) {
            if (name.endsWith(QStringLiteral(".so")) || name.contains(QStringLiteral(".so."))) {
                out.insert(name);
            }
        }
        // Only recurse into real subdirectories (avoid following directory symlinks into loops)
        if (fi.isDir() && !fi.isSymLink() && depth < 2) {
            collectSoNamesInDir(fi.absoluteFilePath(), depth + 1, out);
        }
    }
}

} // namespace

QString DependencyCheckResult::summaryText() const {
    const QStringList issues = allIssues();
    if (issues.isEmpty()) {
        return {};
    }
    return issues.join(QStringLiteral(", "));
}

bool DependencyChecker::isElfFile(const QString& filePath) {
    if (filePath.isEmpty()) {
        return false;
    }
    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile()) {
        return false;
    }
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray magic = f.read(4);
    return magic.size() == 4 &&
           magic[0] == '\x7f' &&
           magic[1] == 'E' &&
           magic[2] == 'L' &&
           magic[3] == 'F';
}

QStringList DependencyChecker::collectBundledLibraryNames(const QString& installDir) {
    QSet<QString> names;
    collectSoNamesInDir(installDir, 0, names);
    QStringList list(names.begin(), names.end());
    list.sort();
    return list;
}

DependencyCheckResult DependencyChecker::parseLddOutput(const QString& stdoutText,
                                                        const QString& stderrText,
                                                        const QStringList& bundledLibNames,
                                                        const QStringList& ignoredMissingLibs) {
    DependencyCheckResult res;
    res.lddAvailable = true;
    res.checked = true;

    QSet<QString> skipLibs;
    for (const QString& name : bundledLibNames) {
        skipLibs.insert(name.trimmed());
    }
    for (const QString& name : ignoredMissingLibs) {
        skipLibs.insert(name.trimmed());
    }

    QSet<QString> seenLibs;
    QSet<QString> seenVersions;

    // 1. glibc standard missing shared library:
    //      libfoo.so.1 => not found
    static const QRegularExpression glibcMissingRe(
        QStringLiteral(R"(^\s*([^\s=>]+)\s*=>\s*not found\b)"));

    // 2. musl missing shared library:
    //      Error loading shared library libfoo.so.1: No such file or directory (needed by ...)
    static const QRegularExpression muslMissingRe(
        QStringLiteral(R"(Error loading shared library\s+([^:\s]+):)"));

    // 3. Early glibc dynamic linker failure:
    //      ./app: error while loading shared libraries: libfoo.so.1: cannot open shared object file
    static const QRegularExpression loaderErrorRe(
        QStringLiteral(R"(error while loading shared libraries:\s*([^:\s]+):)"));

    // 4. glibc/libstdc++ symbol version mismatch:
    //      /path/app: /usr/lib64/libc.so.6: version `GLIBC_2.40' not found (required by /path/app)
    static const QRegularExpression symbolVersionRe(
        QStringLiteral(R"RE(([^:\s]+):\s*version\s+[`']([^`']+)'\s+not found\b)RE"));
    static const QRegularExpression bareSymbolVersionRe(
        QStringLiteral(R"RE(version\s+[`']([^`']+)'\s+not found\b)RE"));

    auto addMissingLib = [&](const QString& rawName) {
        const QString libName = QFileInfo(rawName.trimmed()).fileName();
        if (libName.isEmpty() || skipLibs.contains(libName) || seenLibs.contains(libName)) {
            return;
        }
        seenLibs.insert(libName);
        res.missingLibraries.push_back(libName);
    };

    auto addMissingVersion = [&](const QString& entry) {
        if (entry.isEmpty() || seenVersions.contains(entry)) {
            return;
        }
        seenVersions.insert(entry);
        res.missingSymbolVersions.push_back(entry);
    };

    const QString combined = stdoutText + QLatin1Char('\n') + stderrText;
    const QStringList lines = combined.split(QLatin1Char('\n'), Qt::SkipEmptyParts);

    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty()) {
            continue;
        }

        if (const auto m = glibcMissingRe.match(rawLine); m.hasMatch()) {
            addMissingLib(m.captured(1));
            continue;
        }

        if (const auto m = muslMissingRe.match(line); m.hasMatch()) {
            addMissingLib(m.captured(1));
            continue;
        }

        if (const auto m = loaderErrorRe.match(line); m.hasMatch()) {
            addMissingLib(m.captured(1));
            continue;
        }

        if (const auto m = symbolVersionRe.match(line); m.hasMatch()) {
            const QString libBase = QFileInfo(m.captured(1)).fileName();
            const QString ver = m.captured(2).trimmed();
            if (!skipLibs.contains(libBase)) {
                addMissingVersion(libBase.isEmpty() ? ver
                                                    : QStringLiteral("%1 (%2)").arg(libBase, ver));
            }
            continue;
        }

        if (const auto m = bareSymbolVersionRe.match(line); m.hasMatch()) {
            addMissingVersion(m.captured(1).trimmed());
            continue;
        }
    }

    return res;
}

DependencyCheckResult DependencyChecker::checkBinary(const QString& binaryPath,
                                                     const QString& installDir,
                                                     const QStringList& ignoredMissingLibs) {
    DependencyCheckResult res;
    if (!isElfFile(binaryPath)) {
        res.checked = false;
        res.skippedNotElf = true;
        return res;
    }

    const QString lddExe = QStandardPaths::findExecutable(QStringLiteral("ldd"));
    if (lddExe.isEmpty()) {
        res.lddAvailable = false;
        res.checked = false;
        return res;
    }

    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    // Force C locale so glibc/musl messages always use English ("not found")
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("LANG"), QStringLiteral("C"));
    proc.setProcessEnvironment(env);
    proc.setProgram(lddExe);
    proc.setArguments({binaryPath});

    proc.start();
    if (!proc.waitForStarted(2000)) {
        res.lddAvailable = false;
        res.checked = false;
        res.error = QStringLiteral("Failed to start ldd: %1").arg(proc.errorString());
        return res;
    }

    if (!proc.waitForFinished(kLddTimeoutMs)) {
        proc.kill();
        proc.waitForFinished(1000);
        res.checked = false;
        res.error = QStringLiteral("Dependency check timed out");
        return res;
    }

    const QString stdoutText = QString::fromUtf8(proc.readAllStandardOutput());
    const QString stderrText = QString::fromUtf8(proc.readAllStandardError());
    const QString combined = stdoutText + QLatin1Char('\n') + stderrText;

    if (combined.contains(QStringLiteral("not a dynamic executable")) ||
        combined.contains(QStringLiteral("statically linked"))) {
        res.lddAvailable = true;
        res.checked = true;
        return res;
    }

    const QStringList bundled = installDir.isEmpty() ? QStringList{}
                                                     : collectBundledLibraryNames(installDir);
    return parseLddOutput(stdoutText, stderrText, bundled, ignoredMissingLibs);
}

} // namespace tu
