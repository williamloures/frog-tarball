#pragma once

#include <QString>
#include <optional>

namespace tu {

class AsarReader {
public:
    // Reads package.json "version" from <appDir>/resources/app.asar
    // (supporting both packed and app.asar.unpacked entries),
    // with fallback to <appDir>/resources/app/package.json.
    static std::optional<QString> readVersion(const QString& appDir, QString* errorOut = nullptr);

    // Reads package.json "version" directly from a specific .asar file path.
    static std::optional<QString> readVersionFromAsarFile(const QString& asarPath, QString* errorOut = nullptr);
};

} // namespace tu
