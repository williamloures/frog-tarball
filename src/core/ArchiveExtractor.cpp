#include "core/ArchiveExtractor.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <archive.h>
#include <archive_entry.h>
#include <filesystem>
#include <memory>

namespace tu {

namespace {

struct ArchiveReadDeleter {
    void operator()(archive* a) const {
        if (a) {
            archive_read_close(a);
            archive_read_free(a);
        }
    }
};

struct ArchiveWriteDeleter {
    void operator()(archive* a) const {
        if (a) {
            archive_write_close(a);
            archive_write_free(a);
        }
    }
};

using ArchiveReadPtr = std::unique_ptr<archive, ArchiveReadDeleter>;
using ArchiveWritePtr = std::unique_ptr<archive, ArchiveWriteDeleter>;

ArchiveReadPtr openArchiveForRead(const QString& archivePath, QString* errorOut) {
    ArchiveReadPtr a(archive_read_new());
    if (!a) {
        if (errorOut) *errorOut = QStringLiteral("Failed to allocate libarchive reader");
        return nullptr;
    }
    archive_read_support_filter_all(a.get());
    archive_read_support_format_all(a.get());

    const QByteArray pathBytes = QFile::encodeName(archivePath);
    if (archive_read_open_filename(a.get(), pathBytes.constData(), 65536) != ARCHIVE_OK) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to open archive '%1': %2")
                            .arg(archivePath, QString::fromUtf8(archive_error_string(a.get())));
        }
        return nullptr;
    }
    return a;
}

// Normalizes an archive entry path, returning empty string if unsafe (absolute or contains "..").
bool sanitizeEntryPath(const QString& rawPath, QString& normalizedOut, QString* errorOut) {
    QString p = rawPath;
    if (p.isEmpty()) {
        normalizedOut.clear();
        return true;
    }
    if (p.startsWith(QLatin1Char('/')) || p.startsWith(QLatin1Char('\\'))) {
        if (errorOut) *errorOut = QStringLiteral("Archive contains absolute path: %1").arg(rawPath);
        return false;
    }

    // Strip leading "./" segments
    while (p.startsWith(QStringLiteral("./"))) {
        p.remove(0, 2);
    }
    if (p == QStringLiteral(".")) {
        normalizedOut.clear();
        return true;
    }
    while (p.endsWith(QLatin1Char('/'))) {
        p.chop(1);
    }

    const QStringList parts = p.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& seg : parts) {
        if (seg == QStringLiteral("..")) {
            if (errorOut) *errorOut = QStringLiteral("Archive contains path traversal entry: %1").arg(rawPath);
            return false;
        }
    }

    normalizedOut = parts.join(QLatin1Char('/'));
    return true;
}

// Pass 1: verify all paths and detect if every entry shares a single top-level directory.
bool detectSingleTopLevelDir(const QString& archivePath, QString& commonPrefixOut, QString* errorOut) {
    auto a = openArchiveForRead(archivePath, errorOut);
    if (!a) {
        return false;
    }

    QSet<QString> topLevels;
    bool hasNestedUnderTop = false;
    archive_entry* entry = nullptr;
    int r = ARCHIVE_OK;

    while ((r = archive_read_next_header(a.get(), &entry)) == ARCHIVE_OK) {
        const char* raw = archive_entry_pathname(entry);
        QString norm;
        if (!sanitizeEntryPath(QString::fromUtf8(raw ? raw : ""), norm, errorOut)) {
            return false;
        }
        if (!norm.isEmpty()) {
            const qsizetype slash = norm.indexOf(QLatin1Char('/'));
            if (slash < 0) {
                topLevels.insert(norm);
            } else {
                topLevels.insert(norm.left(slash));
                hasNestedUnderTop = true;
            }
        }
        archive_read_data_skip(a.get());
    }

    if (r != ARCHIVE_EOF) {
        if (errorOut) {
            *errorOut = QStringLiteral("Error scanning archive: %1")
                            .arg(QString::fromUtf8(archive_error_string(a.get())));
        }
        return false;
    }

    if (topLevels.size() == 1 && hasNestedUnderTop) {
        commonPrefixOut = *topLevels.constBegin();
    } else {
        commonPrefixOut.clear();
    }
    return true;
}

bool isSafeSymlinkTarget(const std::filesystem::path& destRootCanonical,
                         const std::filesystem::path& entryFullPath,
                         const QString& linkTarget) {
    if (linkTarget.startsWith(QLatin1Char('/'))) {
        return false;
    }
    std::error_code ec;
    const auto resolved = std::filesystem::weakly_canonical(
        entryFullPath.parent_path() / std::filesystem::path(linkTarget.toStdString()), ec);
    if (ec) {
        return false;
    }

    auto rootIt = destRootCanonical.begin();
    auto resIt = resolved.begin();
    for (; rootIt != destRootCanonical.end(); ++rootIt, ++resIt) {
        if (resIt == resolved.end() || *rootIt != *resIt) {
            return false;
        }
    }
    return true;
}

int copyArchiveData(archive* ar, archive* aw, const std::atomic<bool>* cancelFlag) {
    const void* buff = nullptr;
    size_t size = 0;
    la_int64_t offset = 0;

    for (;;) {
        if (cancelFlag && cancelFlag->load()) {
            return ARCHIVE_FATAL;
        }
        const int r = archive_read_data_block(ar, &buff, &size, &offset);
        if (r == ARCHIVE_EOF) {
            return ARCHIVE_OK;
        }
        if (r < ARCHIVE_OK) {
            return r;
        }
        const int w = archive_write_data_block(aw, buff, size, offset);
        if (w < ARCHIVE_OK) {
            return w;
        }
    }
}

} // namespace

ExtractResult ArchiveExtractor::extract(
    const QString& archivePath,
    const QString& destDir,
    bool stripSingleTopLevel,
    const std::atomic<bool>* cancelFlag,
    const std::function<void(int entriesDone)>& progressCb) {
    ExtractResult result;

    if (!QDir().mkpath(destDir)) {
        result.error = QStringLiteral("Failed to create destination directory: %1").arg(destDir);
        return result;
    }

    QString stripPrefix;
    if (stripSingleTopLevel) {
        QString scanErr;
        if (!detectSingleTopLevelDir(archivePath, stripPrefix, &scanErr)) {
            result.error = scanErr;
            return result;
        }
        result.strippedPrefix = stripPrefix;
    }

    if (cancelFlag && cancelFlag->load()) {
        result.error = QStringLiteral("Extraction cancelled");
        return result;
    }

    std::error_code ec;
    const auto destCanonical = std::filesystem::weakly_canonical(
        std::filesystem::path(destDir.toStdString()), ec);
    if (ec) {
        result.error = QStringLiteral("Failed to canonicalize destination directory: %1").arg(destDir);
        return result;
    }

    QString openErr;
    auto ar = openArchiveForRead(archivePath, &openErr);
    if (!ar) {
        result.error = openErr;
        return result;
    }

    ArchiveWritePtr aw(archive_write_disk_new());
    if (!aw) {
        result.error = QStringLiteral("Failed to allocate libarchive disk writer");
        return result;
    }

    // Note: archive entry paths are already strictly validated against absolute paths
    // and ".." traversal in sanitizeEntryPath() before prepending destCanonical.
    const int flags = ARCHIVE_EXTRACT_TIME |
                      ARCHIVE_EXTRACT_PERM |
                      ARCHIVE_EXTRACT_SECURE_NODOTDOT |
                      ARCHIVE_EXTRACT_SECURE_SYMLINKS;
    archive_write_disk_set_options(aw.get(), flags);
    archive_write_disk_set_standard_lookup(aw.get());

    archive_entry* entry = nullptr;
    int r = ARCHIVE_OK;
    int count = 0;

    while ((r = archive_read_next_header(ar.get(), &entry)) == ARCHIVE_OK) {
        if (cancelFlag && cancelFlag->load()) {
            result.error = QStringLiteral("Extraction cancelled");
            return result;
        }

        const mode_t fileType = archive_entry_filetype(entry);
        if (fileType != AE_IFREG && fileType != AE_IFDIR && fileType != AE_IFLNK) {
            result.error = QStringLiteral("Archive contains unsupported special file type");
            return result;
        }

        const char* rawPath = archive_entry_pathname(entry);
        QString norm;
        QString pathErr;
        if (!sanitizeEntryPath(QString::fromUtf8(rawPath ? rawPath : ""), norm, &pathErr)) {
            result.error = pathErr;
            return result;
        }

        if (!stripPrefix.isEmpty()) {
            if (norm == stripPrefix) {
                archive_read_data_skip(ar.get());
                continue;
            }
            const QString prefixSlash = stripPrefix + QLatin1Char('/');
            if (norm.startsWith(prefixSlash)) {
                norm.remove(0, prefixSlash.size());
            }
        }

        if (norm.isEmpty()) {
            archive_read_data_skip(ar.get());
            continue;
        }

        const std::filesystem::path targetPath = destCanonical / std::filesystem::path(norm.toStdString());

        if (fileType == AE_IFLNK) {
            const char* sym = archive_entry_symlink(entry);
            const QString symTarget = QString::fromUtf8(sym ? sym : "");
            if (!isSafeSymlinkTarget(destCanonical, targetPath, symTarget)) {
                result.error = QStringLiteral("Archive contains unsafe symlink '%1' -> '%2'")
                                   .arg(norm, symTarget);
                return result;
            }
        }

        // Also handle hardlinks safely by remapping their path
        if (const char* hl = archive_entry_hardlink(entry); hl != nullptr) {
            QString hlNorm;
            QString hlErr;
            if (!sanitizeEntryPath(QString::fromUtf8(hl), hlNorm, &hlErr)) {
                result.error = hlErr;
                return result;
            }
            if (!stripPrefix.isEmpty()) {
                const QString prefixSlash = stripPrefix + QLatin1Char('/');
                if (hlNorm.startsWith(prefixSlash)) {
                    hlNorm.remove(0, prefixSlash.size());
                }
            }
            const std::filesystem::path hlTarget = destCanonical / std::filesystem::path(hlNorm.toStdString());
            const std::string hlStr = hlTarget.string();
            archive_entry_set_hardlink(entry, hlStr.c_str());
        }

        const std::string targetStr = targetPath.string();
        archive_entry_set_pathname(entry, targetStr.c_str());

        if (archive_write_header(aw.get(), entry) < ARCHIVE_OK) {
            result.error = QStringLiteral("Failed extracting '%1': %2")
                               .arg(norm, QString::fromUtf8(archive_error_string(aw.get())));
            return result;
        }

        if (archive_entry_size(entry) > 0) {
            const int cr = copyArchiveData(ar.get(), aw.get(), cancelFlag);
            if (cr != ARCHIVE_OK) {
                if (cancelFlag && cancelFlag->load()) {
                    result.error = QStringLiteral("Extraction cancelled");
                } else {
                    const char* errStr = archive_error_string(ar.get());
                    if (!errStr) errStr = archive_error_string(aw.get());
                    result.error = QStringLiteral("Failed writing '%1': %2")
                                       .arg(norm, QString::fromUtf8(errStr ? errStr : "I/O error"));
                }
                return result;
            }
        }

        if (archive_write_finish_entry(aw.get()) < ARCHIVE_OK) {
            result.error = QStringLiteral("Failed finalizing '%1': %2")
                               .arg(norm, QString::fromUtf8(archive_error_string(aw.get())));
            return result;
        }

        ++count;
        if (progressCb && (count % 20 == 0)) {
            progressCb(count);
        }
    }

    if (r != ARCHIVE_EOF) {
        result.error = QStringLiteral("Archive read error: %1")
                           .arg(QString::fromUtf8(archive_error_string(ar.get())));
        return result;
    }

    result.ok = true;
    result.entriesExtracted = count;
    if (progressCb) {
        progressCb(count);
    }
    return result;
}

} // namespace tu
