#include "core/ProcessCheck.h"

#include <QDir>
#include <filesystem>
#include <unistd.h>

namespace tu {

QVector<RunningProcessInfo> ProcessCheck::findRunningInDir(const QString& appInstallDir,
                                                           bool ignoreSelfPid) {
    QVector<RunningProcessInfo> matches;
    if (appInstallDir.isEmpty()) {
        return matches;
    }

    const qint64 selfPid = static_cast<qint64>(::getpid());

    std::error_code ec;
    const auto canonicalDir = std::filesystem::weakly_canonical(
        std::filesystem::path(appInstallDir.toStdString()), ec);
    if (ec) {
        return matches;
    }

    QString dirPrefix = QString::fromStdString(canonicalDir.string());
    if (!dirPrefix.endsWith(QLatin1Char('/'))) {
        dirPrefix += QLatin1Char('/');
    }

    QDir procDir(QStringLiteral("/proc"));
    const QStringList entries = procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& name : entries) {
        bool ok = false;
        const qint64 pid = name.toLongLong(&ok);
        if (!ok || pid <= 0) {
            continue;
        }
        if (ignoreSelfPid && pid == selfPid) {
            continue;
        }

        const std::filesystem::path exeLink = std::filesystem::path("/proc") / name.toStdString() / "exe";
        std::error_code linkEc;
        const auto target = std::filesystem::read_symlink(exeLink, linkEc);
        if (linkEc) {
            continue;
        }

        QString targetStr = QString::fromStdString(target.string());
        if (targetStr.endsWith(QStringLiteral(" (deleted)"))) {
            targetStr.chop(10);
        }

        if (targetStr.startsWith(dirPrefix)) {
            matches.push_back(RunningProcessInfo{pid, targetStr});
        }
    }

    return matches;
}

} // namespace tu
