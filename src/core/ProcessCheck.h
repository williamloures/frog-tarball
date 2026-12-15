#pragma once

#include <QString>
#include <QVector>

namespace tu {

struct RunningProcessInfo {
    qint64 pid = 0;
    QString exePath;
};

class ProcessCheck {
public:
    // Scans /proc/*/exe to find any running processes whose executable resides
    // inside appInstallDir (including deleted-after-update executables).
    // When ignoreSelfPid is true, skips the current process's PID (used for self-updates).
    static QVector<RunningProcessInfo> findRunningInDir(const QString& appInstallDir,
                                                        bool ignoreSelfPid = false);
};

} // namespace tu
