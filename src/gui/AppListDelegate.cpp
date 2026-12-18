#include "gui/AppListDelegate.h"

#include "gui/GuiWidgets.h"

#include <QApplication>
#include <QColor>
#include <QFontMetrics>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QStyle>
#include <cmath>

namespace tu {

AppListDelegate::AppListDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

QSize AppListDelegate::sizeHint(const QStyleOptionViewItem& option,
                                const QModelIndex& index) const {
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);

    if (index.data(RoleIsSection).toBool()) {
        const QFont secFont = GuiTheme::scaleFont(opt.font, -1.0);
        const QFontMetrics sfm(secFont);
        const bool isFirst = index.data(RoleIsFirstSection).toBool();
        const int extraTop = isFirst ? 6 : 14;
        return QSize(200, qMax(isFirst ? 26 : 34, sfm.height() + extraTop + 6));
    }

    QFont titleFont = opt.font;
    titleFont.setBold(true);
    const QFont subFont = GuiTheme::scaleFont(opt.font, -1.0);
    const QFontMetrics tfm(titleFont);
    const QFontMetrics sfm(subFont);
    const int contentH = tfm.height() + 3 + sfm.height();
    return QSize(240, qMax(54, contentH + 18));
}

void AppListDelegate::paint(QPainter* painter,
                            const QStyleOptionViewItem& option,
                            const QModelIndex& index) const {
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const QRect rect = opt.rect;
    const QStyle* style = opt.widget ? opt.widget->style() : QApplication::style();
    const bool isSection = index.data(RoleIsSection).toBool();

    if (isSection) {
        QFont f = GuiTheme::scaleFont(opt.font, -1.0);
        f.setBold(true);
        painter->setFont(f);

        const QPalette::ColorGroup cg =
            (opt.widget && !opt.widget->isActiveWindow()) ? QPalette::Inactive : QPalette::Active;
        const QColor fg = GuiTheme::blendColors(
            opt.palette.color(cg, QPalette::Text),
            opt.palette.color(cg, QPalette::Base),
            0.70);
        painter->setPen(fg);

        const bool isFirst = index.data(RoleIsFirstSection).toBool();
        const int topInset = isFirst ? 4 : 11;
        const QString title = index.data(Qt::DisplayRole).toString().toUpper();
        const QRect textRect = QStyle::visualRect(
            opt.direction, rect,
            QRect(rect.left() + 10, rect.top() + topInset, rect.width() - 20, rect.height() - topInset - 3));
        const Qt::Alignment align =
            QStyle::visualAlignment(opt.direction, Qt::AlignVCenter | Qt::AlignLeft);
        painter->drawText(textRect, align, title);

        QColor lineColor = opt.palette.color(cg, QPalette::Mid);
        lineColor.setAlpha(90);
        painter->setPen(lineColor);
        painter->drawLine(rect.left() + 8, rect.bottom(), rect.right() - 8, rect.bottom());

        painter->restore();
        return;
    }

    // Native selection / hover background via current Qt style
    QStyleOptionViewItem bgOpt(opt);
    bgOpt.text.clear();
    bgOpt.icon = QIcon();
    style->drawControl(QStyle::CE_ItemViewItem, &bgOpt, painter, bgOpt.widget);

    const bool selected = (opt.state & QStyle::State_Selected);
    const QPalette::ColorGroup cg = opt.palette.currentColorGroup();
    const QColor primaryText =
        opt.palette.color(cg, selected ? QPalette::HighlightedText : QPalette::Text);
    const bool isErrorSub = index.data(RoleIsErrorSubtitle).toBool();

    QColor secondaryText;
    if (selected) {
        secondaryText = opt.palette.color(cg, QPalette::HighlightedText);
        if (!isErrorSub) {
            secondaryText.setAlpha(220);
        }
    } else if (isErrorSub) {
        secondaryText = opt.palette.color(cg, QPalette::Text);
    } else {
        secondaryText = GuiTheme::blendColors(
            opt.palette.color(cg, QPalette::Text),
            opt.palette.color(cg, QPalette::Base),
            0.74);
    }

    // 1. Official icon (scales gently with font height, >= 32px)
    const QFontMetrics baseFm(opt.font);
    const int iconSize = qBound(32, baseFm.height() * 2 + 2, 40);
    constexpr int kPadX = 10;
    const int iconY = rect.top() + (rect.height() - iconSize) / 2;
    const QRect logicalIconRect(rect.left() + kPadX, iconY, iconSize, iconSize);
    const QRect iconRect = QStyle::visualRect(opt.direction, rect, logicalIconRect);

    const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
    if (!icon.isNull()) {
        painter->save();
        if (index.data(RoleIsCompatTool).toBool()) {
            QPainterPath clip;
            clip.addRoundedRect(QRectF(iconRect), 6.0, 6.0);
            painter->setClipPath(clip);
        }
        icon.paint(painter, iconRect, Qt::AlignCenter);
        painter->restore();
    }

    const int textLeft = logicalIconRect.right() + 10;
    const int textRight = rect.right() - 10;
    const int fullTextW = qMax(20, textRight - textLeft);

    // 2. Vertically centered two-line layout metrics
    QFont titleFont = opt.font;
    titleFont.setBold(true);
    const QFont subFont = GuiTheme::scaleFont(opt.font, -1.0);
    const QFontMetrics tfm(titleFont);
    const QFontMetrics sfm(subFont);
    constexpr int kLineGap = 3;
    const int contentH = tfm.height() + kLineGap + sfm.height();
    const int titleTop = rect.top() + (rect.height() - contentH) / 2;

    // 3. Optional compact status pill aligned with title row (omitted if viewport too tight)
    const QString badgeText = index.data(RoleBadgeText).toString();
    int badgeReserve = 0;
    if (!badgeText.isEmpty()) {
        QFont badgeFont = GuiTheme::scaleFont(opt.font, -2.0);
        badgeFont.setBold(true);
        const QFontMetrics bfm(badgeFont);
        const int bw = bfm.horizontalAdvance(badgeText) + 12;
        const int bh = bfm.height() + 4;

        // Only draw badge if at least 72px remain for the app title
        if (fullTextW - bw - 6 >= 72) {
            const int bx = textRight - bw;
            const int by = titleTop + (tfm.height() - bh) / 2;
            const QRect logicalBadgeRect(bx, by, bw, bh);
            const QRect badgeRect = QStyle::visualRect(opt.direction, rect, logicalBadgeRect);

            const auto tone = static_cast<BadgeTone>(
                index.data(RoleBadgeTone).toInt());
            const QColor bg = GuiTheme::badgeBackground(tone, opt.palette);
            const QColor fg = GuiTheme::badgeForeground(tone, opt.palette);

            if (selected) {
                QColor rim = opt.palette.color(cg, QPalette::HighlightedText);
                rim.setAlpha(155);
                painter->setPen(QPen(rim, 1.0));
            } else {
                painter->setPen(Qt::NoPen);
            }
            painter->setBrush(bg);
            painter->drawRoundedRect(QRectF(badgeRect).adjusted(0.5, 0.5, -0.5, -0.5), 4.0, 4.0);

            painter->setFont(badgeFont);
            painter->setPen(fg);
            painter->drawText(badgeRect, Qt::AlignCenter, badgeText);

            badgeReserve = bw + 6;
        }
    }

    const Qt::Alignment textAlign =
        QStyle::visualAlignment(opt.direction, Qt::AlignVCenter | Qt::AlignLeft);

    // 4. App name (line 1, bold)
    painter->setFont(titleFont);
    painter->setPen(primaryText);
    const int titleAvailW = qMax(20, fullTextW - badgeReserve);
    const QString title =
        tfm.elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, titleAvailW);
    const QRect logicalTitleRect(textLeft, titleTop, titleAvailW, tfm.height());
    painter->drawText(QStyle::visualRect(opt.direction, rect, logicalTitleRect), textAlign, title);

    // 5. Secondary line (version / status / live download progress)
    painter->setFont(subFont);
    painter->setPen(secondaryText);
    const QString subtitle =
        sfm.elidedText(index.data(RoleSubtitle).toString(), Qt::ElideRight, fullTextW);
    const QRect logicalSubRect(textLeft, titleTop + tfm.height() + kLineGap, fullTextW, sfm.height());
    painter->drawText(QStyle::visualRect(opt.direction, rect, logicalSubRect), textAlign, subtitle);

    // 6. Subtle thin progress bar along bottom edge when busy
    if (index.data(RoleBusy).toBool()) {
        const int prog = index.data(RoleProgress).toInt();
        const QRect logicalTrack(textLeft, rect.bottom() - 3, fullTextW, 2);
        const QRect trackRect = QStyle::visualRect(opt.direction, rect, logicalTrack);

        QColor trackColor = opt.palette.color(cg, QPalette::Mid);
        trackColor.setAlpha(90);
        painter->fillRect(trackRect, trackColor);

        QColor fillColor = opt.palette.color(cg, selected ? QPalette::HighlightedText : QPalette::Highlight);
        if (prog >= 0 && prog <= 100) {
            const int fillW = (trackRect.width() * prog) / 100;
            const QRect logicalFill(logicalTrack.left(), logicalTrack.top(), fillW, logicalTrack.height());
            painter->fillRect(QStyle::visualRect(opt.direction, rect, logicalFill), fillColor);
        } else {
            const bool allowAnim =
                style && style->styleHint(QStyle::SH_Widget_Animation_Duration, &opt, opt.widget) > 0;
            if (allowAnim) {
                const int indW = qMax(24, trackRect.width() / 3);
                const int travel = qMax(1, trackRect.width() - indW);
                // Smooth back-and-forth pulse
                const qreal posFrac = 0.5 - 0.5 * std::cos(m_animPhase * 2.0 * 3.14159265358979323846);
                const int offset = qRound(travel * posFrac);
                const QRect logicalInd(logicalTrack.left() + offset, logicalTrack.top(),
                                       indW, logicalTrack.height());
                painter->fillRect(QStyle::visualRect(opt.direction, rect, logicalInd), fillColor);
            } else {
                // Reduced motion: calm full-width soft accent track instead of a frozen 33% bar
                QColor soft = fillColor;
                soft.setAlpha(150);
                painter->fillRect(trackRect, soft);
            }
        }
    }

    painter->restore();
}

} // namespace tu
