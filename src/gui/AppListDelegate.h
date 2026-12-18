#pragma once

#include <QStyledItemDelegate>

namespace tu {

enum AppListRole {
    RoleIsSection = Qt::UserRole + 1,
    RoleIsFirstSection,
    RoleAppId,
    RoleSubtitle,
    RoleBadgeText,
    RoleBadgeTone,
    RoleBusy,
    RoleProgress,
    RoleIsCompatTool,
    RoleIsErrorSubtitle,
};

class AppListDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit AppListDelegate(QObject* parent = nullptr);

    void setBusyAnimationPhase(qreal phase) { m_animPhase = phase; }

    void paint(QPainter* painter,
               const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;

    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override;

private:
    qreal m_animPhase = 0.0;
};

} // namespace tu
