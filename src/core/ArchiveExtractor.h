#pragma once

#include <QString>
#include <atomic>
#include <functional>

namespace tu {

struct ExtractResult {
    bool ok = false;
    QString error;
    int entriesExtracted = 0;
    QString strippedPrefix;
};

class ArchiveExtractor {
public:
    // Extracts a tarball (.tar.gz, .tar.xz, .tar.zst, .tar.bz2, etc.) into destDir
    // using system libarchive.
    // - If stripSingleTopLevel is true and all archive entries live under one shared
    //   top-level directory (e.g. "Ferdium-linux-7.2.3/"), that prefix is stripped.
    // - Rejects path traversal (".."), absolute paths, device/FIFO entries, and symlinks
    //   that escape destDir.
    // - If cancelFlag becomes true, aborts cleanly.
    static ExtractResult extract(
        const QString& archivePath,
        const QString& destDir,
        bool stripSingleTopLevel = true,
        const std::atomic<bool>* cancelFlag = nullptr,
        const std::function<void(int entriesDone)>& progressCb = nullptr);
};

} // namespace tu
