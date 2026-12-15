#include "gui/SettingsDialog.h"

#include "core/Paths.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace tu {

SettingsDialog::SettingsDialog(const QString& currentAppsDir,
                               const QString& currentCompatDir,
                               QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("Frog Tarball Settings"));
    setMinimumWidth(540);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(12);

    auto* info = new QLabel(
        QStringLiteral("Choose where Frog Tarball installs desktop applications and Steam Proton builds."),
        this);
    info->setWordWrap(true);
    root->addWidget(info);

    auto* form = new QFormLayout();
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setSpacing(10);

    auto makePickerRow = [this](const QString& initial, const QString& dialogTitle, QLineEdit*& editOut) {
        auto* row = new QWidget(this);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);

        editOut = new QLineEdit(initial, row);
        auto* browseBtn = new QPushButton(QStringLiteral("Browse..."), row);
        connect(browseBtn, &QPushButton::clicked, this, [this, editOut, dialogTitle]() {
            const QString chosen = QFileDialog::getExistingDirectory(this, dialogTitle, editOut->text());
            if (!chosen.isEmpty()) {
                editOut->setText(chosen);
            }
        });
        h->addWidget(editOut, 1);
        h->addWidget(browseBtn);
        return row;
    };

    form->addRow(QStringLiteral("Apps Install Folder:"),
                 makePickerRow(currentAppsDir, QStringLiteral("Select Apps Install Folder"), m_appsEdit));
    form->addRow(QStringLiteral("Steam Proton Folder:"),
                 makePickerRow(currentCompatDir, QStringLiteral("Select Steam compatibilitytools.d Folder"), m_compatEdit));
    root->addLayout(form);

    auto* btnBox = new QDialogButtonBox(
        QDialogButtonBox::RestoreDefaults | QDialogButtonBox::Cancel | QDialogButtonBox::Save,
        this);
    connect(btnBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(btnBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(btnBox->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this]() {
        const Paths def = Paths::systemDefault();
        m_appsEdit->setText(def.appsDir);
        m_compatEdit->setText(def.compatToolsDir);
    });
    root->addWidget(btnBox);
}

QString SettingsDialog::appsDir() const {
    return m_appsEdit->text().trimmed();
}

QString SettingsDialog::compatToolsDir() const {
    return m_compatEdit->text().trimmed();
}

} // namespace tu
