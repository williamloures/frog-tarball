#pragma once

#include <QStyledItemDelegate>

namespace tu {

enum AppListRole {
    RoleIsSection = Qt::UserRole + 1,
    RoleAppId,
    RoleSubtitle,
    RoleBadgeText,
    RoleBadgeBgHex,
    RoleBadgeFgHex,
    RoleBusy,
    RoleProgress,
};

class AppListDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit AppListDelegate(QObject* parent = nullptr);

    void paint(QPainter* painter,
               const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;

    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override;
};

} // namespace tu
