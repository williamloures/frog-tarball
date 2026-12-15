#include "core/Version.h"

#include <QRegularExpression>
#include <algorithm>

namespace tu {

namespace {

const QRegularExpression& preKeywordRegex() {
    static const QRegularExpression re(
        QStringLiteral(R"((?:^|[.\-_])(alpha|beta|rc|nightly|canary|dev|pre|preview|snapshot|wip)(?:[.\-_\d]|$))"),
        QRegularExpression::CaseInsensitiveOption);
    return re;
}

const QRegularExpression& numberRegex() {
    static const QRegularExpression re(QStringLiteral(R"(\d+)"));
    return re;
}

const QRegularExpression& preTokenRegex() {
    static const QRegularExpression re(QStringLiteral(R"(\d+|[a-zA-Z]+)"));
    return re;
}

const QRegularExpression& leadingNonDigitsRegex() {
    static const QRegularExpression re(QStringLiteral(R"(^[^0-9]+)"));
    return re;
}

int comparePreTokens(const QVector<PreToken>& a, const QVector<PreToken>& b) {
    const qsizetype count = std::min(a.size(), b.size());
    for (qsizetype i = 0; i < count; ++i) {
        const auto& ta = a[i];
        const auto& tb = b[i];
        if (ta.isNumeric != tb.isNumeric) {
            // Numeric identifiers sort before non-numeric identifiers (SemVer 2.0)
            return ta.isNumeric ? -1 : 1;
        }
        if (ta.isNumeric) {
            if (ta.num != tb.num) {
                return ta.num < tb.num ? -1 : 1;
            }
        } else {
            const int cmp = ta.text.compare(tb.text, Qt::CaseInsensitive);
            if (cmp != 0) {
                return cmp < 0 ? -1 : 1;
            }
        }
    }
    if (a.size() != b.size()) {
        return a.size() < b.size() ? -1 : 1;
    }
    return 0;
}

} // namespace

QString Version::normalize(const QString& versionStr) {
    QString v = versionStr.trimmed();
    while (v.startsWith(QLatin1Char('v')) || v.startsWith(QLatin1Char('V'))) {
        v.remove(0, 1);
    }
    return v;
}

bool Version::isPreReleaseTag(const QString& versionStr) {
    const QString v = versionStr.trimmed();
    if (v.isEmpty()) {
        return false;
    }
    return preKeywordRegex().match(v).hasMatch();
}

std::optional<ParsedVersion> Version::parse(const QString& versionStr) {
    QString v = versionStr.trimmed();
    if (v.isEmpty()) {
        return std::nullopt;
    }

    // Strip SemVer build metadata (+...)
    const qsizetype plusIdx = v.indexOf(QLatin1Char('+'));
    if (plusIdx >= 0) {
        v = v.left(plusIdx);
    }

    // Strip any leading non-digit prefix ("v", "GE-Proton", "cachyos-", etc.)
    QString body = v;
    body.remove(leadingNonDigitsRegex());
    if (body.isEmpty()) {
        return std::nullopt;
    }

    QString mainPart = body;
    QString prePart;

    // Split at the first pre-release keyword if present
    // (avoids falsely splitting hyphenated stable tags like "11-19" or "11.0-20261203-slr")
    const auto preMatch = preKeywordRegex().match(body);
    if (preMatch.hasMatch()) {
        const qsizetype splitAt = preMatch.capturedStart(0);
        mainPart = body.left(splitAt);
        prePart = body.mid(splitAt);
        while (prePart.startsWith(QLatin1Char('-')) ||
               prePart.startsWith(QLatin1Char('.')) ||
               prePart.startsWith(QLatin1Char('_'))) {
            prePart.remove(0, 1);
        }
    }

    ParsedVersion out;
    out.raw = versionStr.trimmed();

    auto numIt = numberRegex().globalMatch(mainPart);
    while (numIt.hasNext()) {
        const auto m = numIt.next();
        bool ok = false;
        const int n = m.captured(0).toInt(&ok);
        if (ok) {
            out.numbers.push_back(n);
        }
    }

    if (out.numbers.isEmpty()) {
        return std::nullopt;
    }

    if (!prePart.isEmpty()) {
        out.isPreRelease = true;
        auto preIt = preTokenRegex().globalMatch(prePart);
        while (preIt.hasNext()) {
            const auto m = preIt.next();
            const QString tok = m.captured(0);
            bool ok = false;
            const int n = tok.toInt(&ok);
            PreToken pt;
            if (ok) {
                pt.isNumeric = true;
                pt.num = n;
            } else {
                pt.isNumeric = false;
                pt.text = tok.toLower();
            }
            out.preTokens.push_back(pt);
        }
    }

    return out;
}

VersionCompare Version::compare(const QString& aStr, const QString& bStr) {
    const auto a = parse(aStr);
    const auto b = parse(bStr);
    if (!a.has_value() || !b.has_value()) {
        return VersionCompare::Unknown;
    }

    const qsizetype maxNums = std::max(a->numbers.size(), b->numbers.size());
    for (qsizetype i = 0; i < maxNums; ++i) {
        const int na = i < a->numbers.size() ? a->numbers[i] : 0;
        const int nb = i < b->numbers.size() ? b->numbers[i] : 0;
        if (na != nb) {
            return na > nb ? VersionCompare::Newer : VersionCompare::Older;
        }
    }

    if (a->isPreRelease != b->isPreRelease) {
        // Stable (isPreRelease == false) is newer than pre-release (isPreRelease == true)
        return a->isPreRelease ? VersionCompare::Older : VersionCompare::Newer;
    }

    if (a->isPreRelease) {
        const int preCmp = comparePreTokens(a->preTokens, b->preTokens);
        if (preCmp != 0) {
            return preCmp > 0 ? VersionCompare::Newer : VersionCompare::Older;
        }
    }

    return VersionCompare::Same;
}

} // namespace tu
