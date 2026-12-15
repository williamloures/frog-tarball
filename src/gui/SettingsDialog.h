#pragma once

#include <QDialog>
#include <QLineEdit>

namespace tu {

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    SettingsDialog(const QString& currentAppsDir,
                   const QString& currentCompatDir,
                   QWidget* parent = nullptr);

    QString appsDir() const;
    QString compatToolsDir() const;

private:
    QLineEdit* m_appsEdit = nullptr;
    QLineEdit* m_compatEdit = nullptr;
};

} // namespace tu
