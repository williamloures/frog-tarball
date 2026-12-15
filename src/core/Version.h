#pragma once

#include <QString>
#include <QVector>
#include <optional>
#include <variant>

namespace tu {

enum class VersionCompare {
    Older,
    Same,
    Newer,
    Unknown
};

struct PreToken {
    bool isNumeric = false;
    int num = 0;
    QString text;

    bool operator==(const PreToken& other) const = default;
};

struct ParsedVersion {
    QString raw;
    QVector<int> numbers;
    bool isPreRelease = false;
    QVector<PreToken> preTokens;
};

class Version {
public:
    // Checks whether a tag or version string represents a pre-release
    // (e.g. alpha, beta, rc, nightly, canary, dev, pre, preview, snapshot, wip).
    static bool isPreReleaseTag(const QString& versionStr);

    // Parses a version string such as "v7.2.4-nightly.3" or "2.22.4".
    static std::optional<ParsedVersion> parse(const QString& versionStr);

    // Compares version a against b:
    //   Newer if a > b, Older if a < b, Same if a == b, Unknown if unparseable.
    // Stable releases sort higher than pre-releases with the same base numbers.
    static VersionCompare compare(const QString& a, const QString& b);

    // Strips leading 'v'/'V' for consistent display if needed.
    static QString normalize(const QString& versionStr);
};

} // namespace tu
