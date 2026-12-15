#include "gui/AppListDelegate.h"

#include <QApplication>
#include <QColor>
#include <QFontMetrics>
#include <QIcon>
#include <QPainter>
#include <QPalette>
#include <QStyle>

namespace tu {

AppListDelegate::AppListDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

QSize AppListDelegate::sizeHint(const QStyleOptionViewItem& option,
                                const QModelIndex& index) const {
    const QFontMetrics fm(option.font);
    if (index.data(RoleIsSection).toBool()) {
        return QSize(200, qMax(26, fm.height() + 10));
    }
    return QSize(240, qMax(52, fm.height() * 2 + 18));
}

void AppListDelegate::paint(QPainter* painter,
                            const QStyleOptionViewItem& option,
                            const QModelIndex& index) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const QRect rect = option.rect;
    const bool isSection = index.data(RoleIsSection).toBool();

    if (isSection) {
        QFont f = option.font;
        f.setBold(true);
        if (f.pointSize() > 1) {
            f.setPointSize(f.pointSize() - 1);
        }
        painter->setFont(f);

        QColor sectionColor = option.palette.color(QPalette::Active, QPalette::PlaceholderText);
        if (!sectionColor.isValid()) {
            sectionColor = option.palette.color(QPalette::Active, QPalette::WindowText);
            sectionColor.setAlpha(170);
        }
        painter->setPen(sectionColor);

        const QString title = index.data(Qt::DisplayRole).toString().toUpper();
        const QRect textRect = rect.adjusted(10, 4, -10, -2);
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, title);

        QColor lineColor = option.palette.color(QPalette::Mid);
        lineColor.setAlpha(90);
        painter->setPen(lineColor);
        painter->drawLine(rect.left() + 8, rect.bottom(), rect.right() - 8, rect.bottom());

        painter->restore();
        return;
    }

    // Native selection / hover background via current Qt style
    QStyleOptionViewItem bgOpt(option);
    bgOpt.text.clear();
    bgOpt.icon = QIcon();
    const QStyle* style = bgOpt.widget ? bgOpt.widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &bgOpt, painter, bgOpt.widget);

    const bool selected = (option.state & QStyle::State_Selected);
    const QColor primaryText =
        option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
    QColor secondaryText =
        selected ? option.palette.color(QPalette::HighlightedText)
                 : option.palette.color(QPalette::PlaceholderText);
    if (selected) {
        secondaryText.setAlpha(215);
    }

    // 1. Official icon (32x32)
    constexpr int kIconSize = 32;
    constexpr int kPadX = 10;
    const int iconY = rect.top() + (rect.height() - kIconSize) / 2;
    const QRect iconRect(rect.left() + kPadX, iconY, kIconSize, kIconSize);
    const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
    if (!icon.isNull()) {
        icon.paint(painter, iconRect, Qt::AlignCenter);
    }

    const int textLeft = iconRect.right() + 10;
    const int textRight = rect.right() - 10;

    // 2. Optional compact status pill on the top-right (aligned with title row)
    QFont titleFont = option.font;
    titleFont.setBold(true);
    const QFontMetrics tfm(titleFont);
    const int titleTop = rect.top() + 7;

    const QString badgeText = index.data(RoleBadgeText).toString();
    int badgeWidth = 0;
    if (!badgeText.isEmpty()) {
        QFont badgeFont = option.font;
        badgeFont.setBold(true);
        if (badgeFont.pointSize() > 2) {
            badgeFont.setPointSize(badgeFont.pointSize() - 2);
        }
        const QFontMetrics bfm(badgeFont);
        const int bw = bfm.horizontalAdvance(badgeText) + 12;
        const int bh = bfm.height() + 4;
        const int bx = textRight - bw;
        const int by = titleTop + (tfm.height() - bh) / 2;
        const QRect badgeRect(bx, by, bw, bh);

        const QColor bg(index.data(RoleBadgeBgHex).toString());
        const QColor fg(index.data(RoleBadgeFgHex).toString());
        painter->setPen(Qt::NoPen);
        painter->setBrush(bg.isValid() ? bg : option.palette.color(QPalette::Mid));
        painter->drawRoundedRect(badgeRect, 4, 4);

        painter->setFont(badgeFont);
        painter->setPen(fg.isValid() ? fg : Qt::white);
        painter->drawText(badgeRect, Qt::AlignCenter, badgeText);

        badgeWidth = bw + 6;
    }

    // 3. App name (line 1, bold)
    painter->setFont(titleFont);
    painter->setPen(primaryText);
    const int titleAvailW = qMax(20, textRight - badgeWidth - textLeft);
    const QString title =
        tfm.elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, titleAvailW);
    const QRect titleRect(textLeft, titleTop, titleAvailW, tfm.height());
    painter->drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft, title);

    // 4. Secondary line (version / status / live download progress)
    QFont subFont = option.font;
    if (subFont.pointSize() > 1) {
        subFont.setPointSize(subFont.pointSize() - 1);
    }
    painter->setFont(subFont);
    painter->setPen(secondaryText);
    const QFontMetrics sfm(subFont);
    const int subAvailW = qMax(20, textRight - textLeft);
    const QString subtitle =
        sfm.elidedText(index.data(RoleSubtitle).toString(), Qt::ElideRight, subAvailW);
    const QRect subRect(textLeft, titleRect.bottom() + 3, subAvailW, sfm.height());
    painter->drawText(subRect, Qt::AlignVCenter | Qt::AlignLeft, subtitle);

    // 5. Subtle thin progress bar along bottom edge when busy
    if (index.data(RoleBusy).toBool()) {
        const int prog = index.data(RoleProgress).toInt();
        const QRect trackRect(textLeft, rect.bottom() - 3, subAvailW, 2);
        QColor trackColor = option.palette.color(QPalette::Mid);
        trackColor.setAlpha(90);
        painter->fillRect(trackRect, trackColor);

        QColor fillColor = option.palette.color(QPalette::Highlight);
        if (selected) {
            fillColor = option.palette.color(QPalette::HighlightedText);
        }
        if (prog >= 0 && prog <= 100) {
            const int fillW = (trackRect.width() * prog) / 100;
            painter->fillRect(QRect(trackRect.left(), trackRect.top(), fillW, trackRect.height()),
                              fillColor);
        } else {
            const int indW = qMax(24, trackRect.width() / 3);
            painter->fillRect(QRect(trackRect.left(), trackRect.top(), indW, trackRect.height()),
                              fillColor);
        }
    }

    painter->restore();
}

} // namespace tu
