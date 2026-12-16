#pragma once

#include <QString>
#include <QStringList>

namespace tu {

struct DependencyCheckResult {
    bool lddAvailable = true;
    bool checked = false;
    bool skippedNotElf = false;
    QStringList missingLibraries;      // e.g. "libnss3.so", "libasound.so.2"
    QStringList missingSymbolVersions; // e.g. "libc.so.6 (GLIBC_2.40)"
    QString error;                     // Non-empty only if running ldd itself failed/timed out

    bool hasIssues() const {
        return !missingLibraries.isEmpty() || !missingSymbolVersions.isEmpty();
    }

    QStringList allIssues() const {
        QStringList out = missingLibraries;
        out.append(missingSymbolVersions);
        return out;
    }

    QString summaryText() const;
};

class DependencyChecker {
public:
    // Checks ELF shared library dependencies of binaryPath using `ldd` (with LC_ALL=C).
    // - Non-ELF files (e.g. shell/Python wrappers) are skipped cleanly (skippedNotElf = true).
    // - Missing .so names that exist bundled inside installDir (up to depth 2) or in
    //   ignoredMissingLibs are filtered out to prevent false positives.
    static DependencyCheckResult checkBinary(const QString& binaryPath,
                                             const QString& installDir = QString(),
                                             const QStringList& ignoredMissingLibs = {});

    // Pure helpers (unit-testable offline)
    static bool isElfFile(const QString& filePath);
    static QStringList collectBundledLibraryNames(const QString& installDir);
    static DependencyCheckResult parseLddOutput(const QString& stdoutText,
                                                const QString& stderrText,
                                                const QStringList& bundledLibNames = {},
                                                const QStringList& ignoredMissingLibs = {});
};

} // namespace tu
