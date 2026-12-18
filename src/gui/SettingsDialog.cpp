#include "gui/SettingsDialog.h"

#include "gui/GuiWidgets.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace tu {

SettingsDialog::SettingsDialog(const Paths& currentPaths,
                               bool readOnlySandbox,
                               QWidget* parent)
    : QDialog(parent), m_readOnly(readOnlySandbox) {
    setWindowTitle(readOnlySandbox ? QStringLiteral("Settings (Sandbox — Read Only)")
                                   : QStringLiteral("Settings"));
    setMinimumWidth(560);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(12);

    auto* info = new QLabel(
        readOnlySandbox
            ? QStringLiteral("Frog Tarball is running in sandbox mode. Directory settings are read-only while isolated to %1.")
                  .arg(currentPaths.sandboxRoot)
            : QStringLiteral("Choose where Frog Tarball looks for and installs desktop applications and Steam Proton builds. "
                             "Changing a folder scans the new location without moving apps you already have installed."),
        this);
    info->setWordWrap(true);
    root->addWidget(info);

    auto* form = new QFormLayout();
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setSpacing(10);

    const QIcon browseIcon = GuiTheme::themedIcon(QStringLiteral("document-open-folder"),
                                                  QStringLiteral("folder-open"));

    auto makePickerRow = [&](const QString& labelText,
                             const QString& initial,
                             const QString& dialogTitle,
                             const QString& browseAccessibleName,
                             QLineEdit*& editOut) {
        auto* row = new QWidget(this);
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);

        editOut = new QLineEdit(initial, row);
        editOut->setReadOnly(readOnlySandbox);
        connect(editOut, &QLineEdit::textChanged, this, &SettingsDialog::validateInputs);

        auto* browseBtn = new QPushButton(browseIcon, QStringLiteral("Browse..."), row);
        browseBtn->setAccessibleName(browseAccessibleName);
        browseBtn->setEnabled(!readOnlySandbox);
        connect(browseBtn, &QPushButton::clicked, this, [this, editOut, dialogTitle]() {
            const QString chosen = QFileDialog::getExistingDirectory(this, dialogTitle, editOut->text());
            if (!chosen.isEmpty()) {
                editOut->setText(chosen);
            }
        });
        h->addWidget(editOut, 1);
        h->addWidget(browseBtn);

        auto* lbl = new QLabel(labelText, this);
        lbl->setBuddy(editOut);
        form->addRow(lbl, row);
    };

    makePickerRow(QStringLiteral("&Apps Install Folder:"),
                  currentPaths.appsDir,
                  QStringLiteral("Select Apps Install Folder"),
                  QStringLiteral("Browse Apps Install Folder"),
                  m_appsEdit);
    makePickerRow(QStringLiteral("&Steam Proton Folder:"),
                  currentPaths.compatToolsDir,
                  QStringLiteral("Select Steam Proton Folder"),
                  QStringLiteral("Browse Steam Proton Folder"),
                  m_compatEdit);
    root->addLayout(form);

    // Collapsed-by-default resolved XDG / sandbox paths (auto-expanded in sandbox mode)
    auto* advSection = new CollapsibleSection(QStringLiteral("Advanced Folder Locations"), this);
    auto* advContainer = new QWidget(advSection);
    auto* advForm = new QFormLayout(advContainer);
    advForm->setContentsMargins(12, 4, 0, 4);
    advForm->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    advForm->setHorizontalSpacing(12);
    advForm->setVerticalSpacing(4);
    advForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    auto addReadOnlyPath = [&](const QString& label, const QString& path) {
        auto* pl = new ElidedPathLabel(advContainer);
        pl->setPathInfo(QString(), path);
        advForm->addRow(label, pl);
    };
    addReadOnlyPath(QStringLiteral("App Launchers:"), currentPaths.desktopDir);
    addReadOnlyPath(QStringLiteral("Icons Theme:"), currentPaths.iconsDir);
    addReadOnlyPath(QStringLiteral("Config Base:"), currentPaths.configBaseDir);
    addReadOnlyPath(QStringLiteral("Cache Base:"), currentPaths.cacheBaseDir);
    addReadOnlyPath(QStringLiteral("State Base:"), currentPaths.stateBaseDir);
    if (!readOnlySandbox) {
        addReadOnlyPath(QStringLiteral("Settings File:"), Paths::settingsFilePath());
    }
    advSection->setContentWidget(advContainer);
    advSection->setExpanded(readOnlySandbox);
    root->addWidget(advSection);

    root->addStretch(1);

    if (readOnlySandbox) {
        auto* btnBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
        connect(btnBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
        root->addWidget(btnBox);
    } else {
        auto* btnBox = new QDialogButtonBox(
            QDialogButtonBox::RestoreDefaults | QDialogButtonBox::Cancel | QDialogButtonBox::Save,
            this);
        m_saveBtn = btnBox->button(QDialogButtonBox::Save);
        connect(btnBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(btnBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(btnBox->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this]() {
            const Paths def = Paths::systemDefault();
            m_appsEdit->setText(def.appsDir);
            m_compatEdit->setText(def.compatToolsDir);
        });
        root->addWidget(btnBox);
        validateInputs();
    }
}

void SettingsDialog::validateInputs() {
    if (m_readOnly || !m_saveBtn) {
        return;
    }
    const bool valid = !appsDir().isEmpty() && !compatToolsDir().isEmpty();
    m_saveBtn->setEnabled(valid);
}

QString SettingsDialog::appsDir() const {
    return m_appsEdit->text().trimmed();
}

QString SettingsDialog::compatToolsDir() const {
    return m_compatEdit->text().trimmed();
}

} // namespace tu
