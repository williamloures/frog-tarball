#include "core/AsarReader.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>
#include <cstdint>

namespace tu {

namespace {

constexpr quint32 kMaxHeaderJsonBytes = 32U * 1024U * 1024U; // 32 MiB sanity cap
constexpr qint64 kMaxPackageJsonBytes = 4 * 1024 * 1024;     // 4 MiB sanity cap

std::optional<QString> parseVersionFromPackageJson(const QByteArray& jsonBytes, QString* errorOut) {
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid package.json: %1").arg(err.errorString());
        }
        return std::nullopt;
    }
    const QString version = doc.object().value(QStringLiteral("version")).toString().trimmed();
    if (version.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("package.json has no version field");
        }
        return std::nullopt;
    }
    return version;
}

} // namespace

std::optional<QString> AsarReader::readVersionFromAsarFile(const QString& asarPath, QString* errorOut) {
    QFile file(asarPath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Cannot open %1: %2").arg(asarPath, file.errorString());
        }
        return std::nullopt;
    }

    const QByteArray prefix = file.read(16);
    if (prefix.size() < 16) {
        if (errorOut) {
            *errorOut = QStringLiteral("Truncated ASAR header in %1").arg(asarPath);
        }
        return std::nullopt;
    }

    const quint32 headerSize = qFromLittleEndian<quint32>(reinterpret_cast<const uchar*>(prefix.constData() + 4));
    const quint32 jsonSize = qFromLittleEndian<quint32>(reinterpret_cast<const uchar*>(prefix.constData() + 12));

    if (jsonSize == 0 || jsonSize > kMaxHeaderJsonBytes) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid ASAR header JSON size (%1)").arg(jsonSize);
        }
        return std::nullopt;
    }

    const QByteArray headerBytes = file.read(jsonSize);
    if (headerBytes.size() != static_cast<qsizetype>(jsonSize)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Unexpected EOF while reading ASAR header");
        }
        return std::nullopt;
    }

    QJsonParseError err;
    const QJsonDocument headerDoc = QJsonDocument::fromJson(headerBytes, &err);
    if (err.error != QJsonParseError::NoError || !headerDoc.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid ASAR header JSON: %1").arg(err.errorString());
        }
        return std::nullopt;
    }

    const QJsonObject filesObj = headerDoc.object().value(QStringLiteral("files")).toObject();
    const QJsonValue pkgVal = filesObj.value(QStringLiteral("package.json"));
    if (!pkgVal.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("package.json not found in ASAR archive");
        }
        return std::nullopt;
    }

    const QJsonObject pkgEntry = pkgVal.toObject();
    if (pkgEntry.value(QStringLiteral("unpacked")).toBool(false)) {
        QFile unpacked(asarPath + QStringLiteral(".unpacked/package.json"));
        if (!unpacked.open(QIODevice::ReadOnly)) {
            if (errorOut) {
                *errorOut = QStringLiteral("Cannot open unpacked package.json: %1").arg(unpacked.errorString());
            }
            return std::nullopt;
        }
        return parseVersionFromPackageJson(unpacked.read(kMaxPackageJsonBytes), errorOut);
    }

    bool okOffset = false;
    const qint64 relOffset = pkgEntry.value(QStringLiteral("offset")).toString().toLongLong(&okOffset);
    const qint64 entrySize = static_cast<qint64>(pkgEntry.value(QStringLiteral("size")).toDouble(-1));

    if (!okOffset || relOffset < 0 || entrySize <= 0 || entrySize > kMaxPackageJsonBytes) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid package.json offset/size in ASAR");
        }
        return std::nullopt;
    }

    const qint64 fileOffset = 8LL + static_cast<qint64>(headerSize) + relOffset;
    if (!file.seek(fileOffset)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed seeking to package.json in ASAR");
        }
        return std::nullopt;
    }

    const QByteArray pkgBytes = file.read(entrySize);
    if (pkgBytes.size() != entrySize) {
        if (errorOut) {
            *errorOut = QStringLiteral("Unexpected EOF reading package.json from ASAR");
        }
        return std::nullopt;
    }

    return parseVersionFromPackageJson(pkgBytes, errorOut);
}

std::optional<QString> AsarReader::readVersion(const QString& appDir, QString* errorOut) {
    const QDir dir(appDir);
    const QString asarPath = dir.filePath(QStringLiteral("resources/app.asar"));
    if (QFile::exists(asarPath)) {
        QString asarErr;
        if (auto ver = readVersionFromAsarFile(asarPath, &asarErr); ver.has_value()) {
            return ver;
        }
        if (errorOut) {
            *errorOut = asarErr;
        }
    }

    const QString unpackedPkg = dir.filePath(QStringLiteral("resources/app/package.json"));
    if (QFile::exists(unpackedPkg)) {
        QFile file(unpackedPkg);
        if (file.open(QIODevice::ReadOnly)) {
            return parseVersionFromPackageJson(file.read(kMaxPackageJsonBytes), errorOut);
        }
    }

    if (errorOut && errorOut->isEmpty()) {
        *errorOut = QStringLiteral("No app.asar or app/package.json found in %1").arg(appDir);
    }
    return std::nullopt;
}

} // namespace tu
