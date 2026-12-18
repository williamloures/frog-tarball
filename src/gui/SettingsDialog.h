#pragma once

#include "core/Paths.h"

#include <QDialog>
#include <QLineEdit>
#include <QPushButton>

namespace tu {

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(const Paths& currentPaths,
                            bool readOnlySandbox = false,
                            QWidget* parent = nullptr);

    QString appsDir() const;
    QString compatToolsDir() const;

private:
    void validateInputs();

    QLineEdit* m_appsEdit = nullptr;
    QLineEdit* m_compatEdit = nullptr;
    QPushButton* m_saveBtn = nullptr;
    bool m_readOnly = false;
};

} // namespace tu
