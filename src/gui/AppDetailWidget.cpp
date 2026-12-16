#include "gui/AppDetailWidget.h"

#include "core/DesktopIntegration.h"

#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QIcon>
#include <QVBoxLayout>

namespace tu {

namespace {

QString formatReleaseCell(const std::optional<ReleaseInfo>& rel) {
    if (!rel.has_value()) {
        return QStringLiteral("—");
    }
    if (rel->ageStr.isEmpty()) {
        return QStringLiteral("%1 (%2)").arg(rel->tag, rel->dateStr);
    }
    return QStringLiteral("%1  (%2, %3)").arg(rel->tag, rel->dateStr, rel->ageStr);
}

void styleBadge(QLabel* label, const QString& text, const QString& bgHex, const QString& fgHex) {
    label->setText(text);
    label->setStyleSheet(QStringLiteral(
        "QLabel { background-color: %1; color: %2; border-radius: 4px; "
        "padding: 2px 8px; font-weight: 600; font-size: 11px; }")
                             .arg(bgHex, fgHex));
}

QLabel* makeSelectableLabel(QWidget* parent) {
    auto* lbl = new QLabel(QStringLiteral("—"), parent);
    lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lbl->setWordWrap(true);
    lbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    lbl->setMinimumWidth(0);
    return lbl;
}

} // namespace

AppDetailWidget::AppDetailWidget(const AppManager* manager, QWidget* parent)
    : QWidget(parent), m_manager(manager) {
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(18, 16, 18, 16);
    rootLayout->setSpacing(14);

    // --- Header row: 48x48 icon + title/badge/summary + Releases button ---
    auto* headerLayout = new QHBoxLayout();
    headerLayout->setSpacing(14);

    m_iconLabel = new QLabel(this);
    m_iconLabel->setFixedSize(48, 48);
    m_iconLabel->setAlignment(Qt::AlignCenter);
    headerLayout->addWidget(m_iconLabel, 0, Qt::AlignTop);

    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(3);

    auto* titleRow = new QHBoxLayout();
    titleRow->setSpacing(8);
    m_titleLabel = new QLabel(this);
    QFont titleFont = m_titleLabel->font();
    titleFont.setPointSize(titleFont.pointSize() + 4);
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);
    titleRow->addWidget(m_titleLabel);

    m_channelBadge = new QLabel(this);
    titleRow->addWidget(m_channelBadge, 0, Qt::AlignVCenter);
    titleRow->addStretch();
    titleCol->addLayout(titleRow);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_summaryLabel->setMinimumWidth(0);
    QPalette dimPal = m_summaryLabel->palette();
    dimPal.setColor(QPalette::WindowText, dimPal.color(QPalette::PlaceholderText));
    m_summaryLabel->setPalette(dimPal);
    titleCol->addWidget(m_summaryLabel);

    headerLayout->addLayout(titleCol, 1);

    m_releasesBtn = new QPushButton(QStringLiteral("Releases"), this);
    m_releasesBtn->setIcon(QIcon::fromTheme(QStringLiteral("internet-web-browser")));
    connect(m_releasesBtn, &QPushButton::clicked, this, [this]() {
        if (!m_releasesUrl.isEmpty()) {
            emit openReleasesRequested(m_releasesUrl);
        }
    });
    headerLayout->addWidget(m_releasesBtn, 0, Qt::AlignTop);

    rootLayout->addLayout(headerLayout);

    // Subtle divider under header
    auto* headerLine = new QFrame(this);
    headerLine->setFrameShape(QFrame::HLine);
    headerLine->setFrameShadow(QFrame::Sunken);
    rootLayout->addWidget(headerLine);

    // --- Contextual Action Bar (Progressive Disclosure) ---
    m_actionBar = new QWidget(this);
    auto* actLayout = new QHBoxLayout(m_actionBar);
    actLayout->setContentsMargins(0, 0, 0, 0);
    actLayout->setSpacing(8);

    m_installStableBtn = new QPushButton(QStringLiteral("Install"), m_actionBar);
    m_installStableBtn->setIcon(QIcon::fromTheme(QStringLiteral("download")));
    connect(m_installStableBtn, &QPushButton::clicked, this,
            [this]() { emit installStableRequested(m_currentAppId); });

    m_installPreBtn = new QPushButton(QStringLiteral("Install Pre-release"), m_actionBar);
    m_installPreBtn->setIcon(QIcon::fromTheme(QStringLiteral("applications-development")));
    connect(m_installPreBtn, &QPushButton::clicked, this,
            [this]() { emit installPreReleaseRequested(m_currentAppId); });

    m_updateBtn = new QPushButton(QStringLiteral("Update"), m_actionBar);
    m_updateBtn->setIcon(QIcon::fromTheme(QStringLiteral("system-software-update")));
    connect(m_updateBtn, &QPushButton::clicked, this,
            [this]() { emit updateRequested(m_currentAppId); });

    m_moveToStableBtn = new QPushButton(QStringLiteral("Switch to Stable"), m_actionBar);
    m_moveToStableBtn->setIcon(QIcon::fromTheme(QStringLiteral("go-previous")));
    connect(m_moveToStableBtn, &QPushButton::clicked, this,
            [this]() { emit moveToStableRequested(m_currentAppId); });

    m_moveToPreBtn = new QPushButton(QStringLiteral("Switch to Pre-release"), m_actionBar);
    m_moveToPreBtn->setIcon(QIcon::fromTheme(QStringLiteral("go-next")));
    connect(m_moveToPreBtn, &QPushButton::clicked, this,
            [this]() { emit moveToPreReleaseRequested(m_currentAppId); });

    m_repairIntegrationBtn = new QPushButton(QStringLiteral("Recreate Integration"), m_actionBar);
    m_repairIntegrationBtn->setIcon(QIcon::fromTheme(QStringLiteral("tools-wizard")));
    m_repairIntegrationBtn->setToolTip(
        QStringLiteral("Recreate the .desktop launcher entry, desktop icon, and refresh desktop caches"));
    connect(m_repairIntegrationBtn, &QPushButton::clicked, this,
            [this]() { emit recreateIntegrationRequested(m_currentAppId); });

    m_manageBtn = new QToolButton(m_actionBar);
    m_manageBtn->setText(QStringLiteral("Manage"));
    m_manageBtn->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
    m_manageBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_manageBtn->setPopupMode(QToolButton::InstantPopup);

    m_manageMenu = new QMenu(m_manageBtn);
    m_recreateIntegrationAct = m_manageMenu->addAction(
        QIcon::fromTheme(QStringLiteral("tools-wizard")),
        QStringLiteral("Recreate Desktop Integration"),
        this, [this]() { emit recreateIntegrationRequested(m_currentAppId); });
    m_checkDepsAct = m_manageMenu->addAction(
        QIcon::fromTheme(QStringLiteral("dialog-information")),
        QStringLiteral("Check Dependencies"),
        this, [this]() { emit checkDependenciesRequested(m_currentAppId); });
    m_openFolderAct = m_manageMenu->addAction(
        QIcon::fromTheme(QStringLiteral("folder-open")),
        QStringLiteral("Open Install Folder"),
        this, [this]() { emit openInstallFolderRequested(m_currentAppId); });
    m_checkAppAct = m_manageMenu->addAction(
        QIcon::fromTheme(QStringLiteral("view-refresh")),
        QStringLiteral("Check for Updates"),
        this, [this]() { emit checkAppRequested(m_currentAppId); });
    m_manageMenu->addSeparator();
    m_uninstallAct = m_manageMenu->addAction(
        QIcon::fromTheme(QStringLiteral("edit-delete")),
        QStringLiteral("Uninstall..."),
        this, [this]() { emit uninstallRequested(m_currentAppId); });
    m_cleanAct = m_manageMenu->addAction(
        QIcon::fromTheme(QStringLiteral("edit-clear-all")),
        QStringLiteral("Clean (Full Wipe)..."),
        this, [this]() { emit cleanRequested(m_currentAppId); });
    m_manageBtn->setMenu(m_manageMenu);

    actLayout->addWidget(m_installStableBtn);
    actLayout->addWidget(m_installPreBtn);
    actLayout->addWidget(m_updateBtn);
    actLayout->addWidget(m_moveToStableBtn);
    actLayout->addWidget(m_repairIntegrationBtn);
    actLayout->addWidget(m_moveToPreBtn);
    actLayout->addStretch();
    actLayout->addWidget(m_manageBtn);
    rootLayout->addWidget(m_actionBar);

    // --- Busy Progress Row ---
    m_progressRow = new QWidget(this);
    auto* progLayout = new QHBoxLayout(m_progressRow);
    progLayout->setContentsMargins(0, 0, 0, 0);
    progLayout->setSpacing(10);

    m_progressBar = new QProgressBar(m_progressRow);
    m_progressBar->setMinimumWidth(180);
    m_progressBar->setMaximumHeight(18);
    progLayout->addWidget(m_progressBar, 1);

    m_progressLabel = new QLabel(m_progressRow);
    m_progressLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    progLayout->addWidget(m_progressLabel, 1);

    m_cancelBtn = new QPushButton(QStringLiteral("Cancel"), m_progressRow);
    m_cancelBtn->setIcon(QIcon::fromTheme(QStringLiteral("process-stop")));
    connect(m_cancelBtn, &QPushButton::clicked, this,
            [this]() { emit cancelRequested(m_currentAppId); });
    progLayout->addWidget(m_cancelBtn);

    m_progressRow->setVisible(false);
    rootLayout->addWidget(m_progressRow);

    // --- Inline Error Notice ---
    m_errorBanner = new QFrame(this);
    m_errorBanner->setFrameShape(QFrame::StyledPanel);
    m_errorBanner->setStyleSheet(QStringLiteral(
        "QFrame { background-color: #4a1c1c; border: 1px solid #c94a4a; border-radius: 4px; } "
        "QLabel { color: #ffd9d9; }"));
    auto* errLayout = new QHBoxLayout(m_errorBanner);
    errLayout->setContentsMargins(10, 6, 10, 6);
    m_errorLabel = new QLabel(m_errorBanner);
    m_errorLabel->setWordWrap(true);
    m_errorLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_errorLabel->setMinimumWidth(0);
    m_errorLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    errLayout->addWidget(m_errorLabel);
    m_errorBanner->setVisible(false);
    rootLayout->addWidget(m_errorBanner);

    // --- Inline Dependency Warning Notice (advisory, non-blocking) ---
    m_depWarningBanner = new QFrame(this);
    m_depWarningBanner->setFrameShape(QFrame::StyledPanel);
    m_depWarningBanner->setStyleSheet(QStringLiteral(
        "QFrame { background-color: #4a3514; border: 1px solid #d9822b; border-radius: 4px; } "
        "QLabel { color: #ffebc7; }"));
    auto* warnLayout = new QHBoxLayout(m_depWarningBanner);
    warnLayout->setContentsMargins(10, 6, 10, 6);
    m_depWarningLabel = new QLabel(m_depWarningBanner);
    m_depWarningLabel->setWordWrap(true);
    m_depWarningLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_depWarningLabel->setMinimumWidth(0);
    m_depWarningLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    warnLayout->addWidget(m_depWarningLabel);
    m_depWarningBanner->setVisible(false);
    rootLayout->addWidget(m_depWarningBanner);

    // --- Group 1: Releases & Version ---
    auto* releasesGroup = new QGroupBox(QStringLiteral("Releases"), this);
    m_releasesForm = new QFormLayout(releasesGroup);
    m_releasesForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_releasesForm->setRowWrapPolicy(QFormLayout::DontWrapRows);
    m_releasesForm->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    m_releasesForm->setHorizontalSpacing(14);
    m_releasesForm->setVerticalSpacing(6);

    m_installedValue = makeSelectableLabel(releasesGroup);
    m_stableValue = makeSelectableLabel(releasesGroup);
    m_preKeyLabel = new QLabel(QStringLiteral("Latest Pre-release:"), releasesGroup);
    m_preValue = makeSelectableLabel(releasesGroup);
    m_statusValue = makeSelectableLabel(releasesGroup);

    m_releasesForm->addRow(QStringLiteral("Installed:"), m_installedValue);
    m_releasesForm->addRow(QStringLiteral("Latest Stable:"), m_stableValue);
    m_releasesForm->addRow(m_preKeyLabel, m_preValue);
    m_releasesForm->addRow(QStringLiteral("Status:"), m_statusValue);
    rootLayout->addWidget(releasesGroup);

    // --- Group 2: Installation & Integration ---
    auto* installGroup = new QGroupBox(QStringLiteral("Installation && Integration"), this);
    m_installForm = new QFormLayout(installGroup);
    m_installForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_installForm->setRowWrapPolicy(QFormLayout::DontWrapRows);
    m_installForm->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    m_installForm->setHorizontalSpacing(14);
    m_installForm->setVerticalSpacing(6);

    m_locationValue = makeSelectableLabel(installGroup);
    m_desktopEntryKey = new QLabel(QStringLiteral("Desktop Entry:"), installGroup);
    m_desktopEntryValue = makeSelectableLabel(installGroup);
    m_iconKey = new QLabel(QStringLiteral("Desktop Icon:"), installGroup);
    m_iconValue = makeSelectableLabel(installGroup);
    m_depsKey = new QLabel(QStringLiteral("Shared Libraries:"), installGroup);
    m_depsValue = makeSelectableLabel(installGroup);
    m_compatNoteKey = new QLabel(QStringLiteral("Steam Tool Name:"), installGroup);
    m_compatNoteValue = makeSelectableLabel(installGroup);
    m_repoValue = new QLabel(installGroup);
    m_repoValue->setOpenExternalLinks(false);
    m_repoValue->setTextFormat(Qt::RichText);
    m_repoValue->setWordWrap(true);
    m_repoValue->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_repoValue->setMinimumWidth(0);
    connect(m_repoValue, &QLabel::linkActivated, this,
            [this](const QString& url) { emit openReleasesRequested(url); });

    m_installForm->addRow(QStringLiteral("Install Path:"), m_locationValue);
    m_installForm->addRow(m_desktopEntryKey, m_desktopEntryValue);
    m_installForm->addRow(m_iconKey, m_iconValue);
    m_installForm->addRow(m_depsKey, m_depsValue);
    m_installForm->addRow(m_compatNoteKey, m_compatNoteValue);
    m_installForm->addRow(QStringLiteral("Repository:"), m_repoValue);
    rootLayout->addWidget(installGroup);

    rootLayout->addStretch();
}

int AppDetailWidget::recommendedMinimumWidth() const {
    const int worstActionBarW = m_updateBtn->sizeHint().width() +
                                m_repairIntegrationBtn->sizeHint().width() +
                                m_moveToPreBtn->sizeHint().width() +
                                m_manageBtn->sizeHint().width();
    // Account for root left/right margins (36), 4 layout gaps (32), and scrollbar/frame padding (24).
    return qMax(500, worstActionBarW + 92);
}

QIcon AppDetailWidget::resolveIcon(const AppSpec& spec) const {
    QIcon icon;

    if (!spec.desktop.embeddedIconPath.isEmpty()) {
        icon = QIcon(spec.desktop.embeddedIconPath);
    }

    if (icon.isNull() && m_manager && spec.kind == AppKind::DesktopApp && !spec.desktop.iconName.isEmpty()) {
        const QString expected = DesktopIntegration::expectedIconPath(spec, m_manager->paths());
        if (!expected.isEmpty() && QFile::exists(expected)) {
            icon = QIcon(expected);
        }
    }

    if (icon.isNull() && m_manager) {
        const QString cached = m_manager->cachedIconPathFor(spec.id);
        if (!cached.isEmpty() && QFile::exists(cached)) {
            icon = QIcon(cached);
        }
    }

    if (icon.isNull() && !spec.desktop.iconName.isEmpty()) {
        icon = QIcon::fromTheme(spec.desktop.iconName);
    }
    if (icon.isNull()) {
        icon = QIcon::fromTheme(spec.kind == AppKind::SteamCompatTool
                                    ? QStringLiteral("applications-games")
                                    : QStringLiteral("application-x-executable"));
    }
    return icon;
}

void AppDetailWidget::refreshIcon() {
    if (!m_manager || m_currentAppId.isEmpty()) {
        return;
    }
    if (const AppState* st = m_manager->stateFor(m_currentAppId)) {
        m_iconLabel->setPixmap(resolveIcon(st->spec).pixmap(44, 44));
    }
}

void AppDetailWidget::setAppState(const AppState& st) {
    m_currentAppId = st.spec.id;
    m_releasesUrl = (st.latestStable.has_value() && !st.latestStable->htmlUrl.isEmpty())
                        ? st.latestStable->htmlUrl
                        : QStringLiteral("https://github.com/%1/releases").arg(st.spec.githubRepo);

    // Header
    m_iconLabel->setPixmap(resolveIcon(st.spec).pixmap(44, 44));
    m_titleLabel->setText(st.spec.displayName);
    m_summaryLabel->setText(st.spec.summary);
    m_releasesBtn->setToolTip(QStringLiteral("Open %1 releases on GitHub").arg(st.spec.displayName));

    if (!st.installed) {
        styleBadge(m_channelBadge, QStringLiteral("Not Installed"),
                   QStringLiteral("#555b66"), QStringLiteral("#f0f2f5"));
    } else if (st.installedIsPreRelease) {
        styleBadge(m_channelBadge, QStringLiteral("Pre-release"),
                   QStringLiteral("#7b2cbf"), QStringLiteral("#ffffff"));
    } else {
        styleBadge(m_channelBadge, QStringLiteral("Stable"),
                   QStringLiteral("#2a7b4f"), QStringLiteral("#ffffff"));
    }

    // Busy vs Normal action bar
    m_actionBar->setVisible(!st.busy);
    m_progressRow->setVisible(st.busy);
    if (st.busy) {
        if (st.progressPercent < 0) {
            m_progressBar->setRange(0, 0);
        } else {
            m_progressBar->setRange(0, 100);
            m_progressBar->setValue(st.progressPercent);
        }
        m_progressLabel->setText(st.operationStatus);
    }

    // Contextual primary buttons (concise labels so action bar width stays predictable;
    // exact target tags are shown in tooltips and in the Releases box below).
    const bool showInstall = !st.installed;
    m_installStableBtn->setVisible(showInstall);
    m_installStableBtn->setEnabled(st.canInstallStable());
    m_installStableBtn->setText(QStringLiteral("Install"));
    m_installStableBtn->setToolTip(
        st.latestStable.has_value()
            ? QStringLiteral("Install latest stable release (%1)").arg(st.latestStable->tag)
            : QStringLiteral("Install latest stable release"));

    const bool showInstallPre = !st.installed && st.spec.trackPreReleases;
    m_installPreBtn->setVisible(showInstallPre);
    m_installPreBtn->setEnabled(st.canInstallPreRelease());
    m_installPreBtn->setText(QStringLiteral("Install Pre-release"));
    m_installPreBtn->setToolTip(
        st.latestPreRelease.has_value()
            ? QStringLiteral("Install latest pre-release (%1)").arg(st.latestPreRelease->tag)
            : QStringLiteral("No pre-release available"));

    const bool showUpdate = st.installed && st.hasUpdate();
    m_updateBtn->setVisible(showUpdate);
    m_updateBtn->setEnabled(showUpdate && !st.busy && !st.checking);
    m_updateBtn->setText(QStringLiteral("Update"));
    if (const auto target = st.updateTarget(); target.has_value()) {
        m_updateBtn->setToolTip(QStringLiteral("Update to %1").arg(target->tag));
    } else {
        m_updateBtn->setToolTip(QString());
    }

    const bool showMoveToStable = st.installed && st.installedIsPreRelease;
    m_moveToStableBtn->setVisible(showMoveToStable);
    m_moveToStableBtn->setEnabled(st.canMoveToStable());
    m_moveToStableBtn->setText(QStringLiteral("Switch to Stable"));
    m_moveToStableBtn->setToolTip(
        st.latestStable.has_value()
            ? QStringLiteral("Switch to stable release %1").arg(st.latestStable->tag)
            : QStringLiteral("Switch to stable release"));

    const bool showMoveToPre = st.installed && !st.installedIsPreRelease && st.spec.trackPreReleases;
    m_moveToPreBtn->setVisible(showMoveToPre);
    m_moveToPreBtn->setEnabled(st.canMoveToPreRelease());
    if (st.latestPreRelease.has_value()) {
        m_moveToPreBtn->setToolTip(
            QStringLiteral("Switch to pre-release %1").arg(st.latestPreRelease->tag));
    } else {
        m_moveToPreBtn->setToolTip(QStringLiteral("No pre-release available"));
    }

    const bool missingIntegration =
        st.installed && st.spec.kind == AppKind::DesktopApp && !st.integration.isComplete();
    m_repairIntegrationBtn->setVisible(missingIntegration);
    m_repairIntegrationBtn->setEnabled(st.canRecreateIntegration());

    // Manage dropdown menu
    m_recreateIntegrationAct->setVisible(st.spec.kind == AppKind::DesktopApp);
    m_recreateIntegrationAct->setEnabled(st.canRecreateIntegration());
    m_checkDepsAct->setVisible(st.spec.kind == AppKind::DesktopApp && st.spec.checkSharedLibs);
    m_checkDepsAct->setEnabled(st.canCheckDependencies());
    m_openFolderAct->setEnabled(st.installed && !st.installPath.isEmpty());
    m_checkAppAct->setEnabled(!st.checking && !st.busy);
    m_uninstallAct->setEnabled(st.canUninstall());
    m_cleanAct->setEnabled(st.canClean());
    m_cleanAct->setText(st.installed ? QStringLiteral("Clean (Full Wipe)...")
                                     : QStringLiteral("Clean Leftover Data..."));

    // Error notice
    QString errMsg;
    if (!st.busy) {
        if (!st.lastError.isEmpty()) {
            errMsg = st.lastError;
        } else if (st.fetchError && !st.fetchErrorMessage.isEmpty()) {
            errMsg = QStringLiteral("Release check failed: %1").arg(st.fetchErrorMessage);
        }
    }
    m_errorBanner->setVisible(!errMsg.isEmpty());
    m_errorLabel->setText(errMsg);

    // Advisory dependency warning banner (shown only when ldd detects missing libs / symbol versions)
    const bool showDepWarn = !st.busy && st.installed &&
                             st.spec.kind == AppKind::DesktopApp && st.spec.checkSharedLibs &&
                             st.depCheck.checked && st.depCheck.hasIssues();
    m_depWarningBanner->setVisible(showDepWarn);
    if (showDepWarn) {
        m_depWarningLabel->setText(
            QStringLiteral("Missing system dependencies detected: %1. "
                           "Install the required packages with your distribution's package manager "
                           "(then use Manage → Check Dependencies to re-verify).")
                .arg(st.depCheck.summaryText()));
    }

    // Releases group
    if (!st.installed) {
        m_installedValue->setText(QStringLiteral("Not installed"));
    } else {
        const QString ver = st.installedVersion.isEmpty() ? QStringLiteral("Unknown") : st.installedVersion;
        const QString ch = st.installedIsPreRelease ? QStringLiteral("pre-release") : QStringLiteral("stable");
        m_installedValue->setText(QStringLiteral("%1 (%2)").arg(ver, ch));
    }

    if (st.checking) {
        m_stableValue->setText(QStringLiteral("Checking..."));
        m_preValue->setText(QStringLiteral("Checking..."));
    } else if (st.fetchError) {
        m_stableValue->setText(QStringLiteral("Error"));
        m_preValue->setText(QStringLiteral("Error"));
    } else {
        m_stableValue->setText(formatReleaseCell(st.latestStable));
        QString preText = formatReleaseCell(st.latestPreRelease);
        if (st.latestPreRelease.has_value() && st.preReleaseIsAheadOfStable()) {
            preText += QStringLiteral("  ★ ahead of stable");
        }
        m_preValue->setText(preText);
    }

    m_releasesForm->setRowVisible(m_preValue, st.spec.trackPreReleases);
    m_statusValue->setText(st.statusSummary());

    // Installation & Integration group
    const bool isDesktop = (st.spec.kind == AppKind::DesktopApp);
    if (isDesktop) {
        const QString loc = st.installPath.isEmpty()
                                ? m_manager->paths().appInstallDir(st.spec.installFolder)
                                : st.installPath;
        m_locationValue->setText(st.installed ? loc : QStringLiteral("%1 (not installed yet)").arg(loc));

        m_installForm->setRowVisible(m_desktopEntryValue, true);
        m_installForm->setRowVisible(m_iconValue, true);
        const bool showDepsRow = st.installed && st.spec.checkSharedLibs;
        m_installForm->setRowVisible(m_depsValue, showDepsRow);
        m_installForm->setRowVisible(m_compatNoteValue, false);

        if (showDepsRow) {
            if (st.depChecking) {
                m_depsValue->setText(QStringLiteral("Checking..."));
            } else if (!st.depCheck.error.isEmpty()) {
                m_depsValue->setText(QStringLiteral("Check failed — %1").arg(st.depCheck.error));
            } else if (!st.depCheck.lddAvailable) {
                m_depsValue->setText(QStringLiteral("Unavailable (ldd not found)"));
            } else if (st.depCheck.skippedNotElf) {
                m_depsValue->setText(QStringLiteral("Not applicable (non-ELF launcher)"));
            } else if (!st.depCheck.checked) {
                m_depsValue->setText(QStringLiteral("Not checked yet"));
            } else if (st.depCheck.hasIssues()) {
                m_depsValue->setText(QStringLiteral("Missing: %1").arg(st.depCheck.summaryText()));
            } else {
                m_depsValue->setText(QStringLiteral("OK (no missing libraries detected)"));
            }
        }

        if (!st.installed) {
            m_desktopEntryValue->setText(
                st.integration.desktopEntryExists
                    ? QStringLiteral("Leftover file present — %1").arg(st.integration.desktopFilePath)
                    : QStringLiteral("Will be created at %1").arg(st.integration.desktopFilePath));
            m_iconValue->setText(
                st.integration.iconExists
                    ? QStringLiteral("Leftover icon present — %1").arg(st.integration.iconFilePath)
                    : QStringLiteral("Will be installed at %1").arg(st.integration.iconFilePath));
        } else {
            if (st.integration.desktopEntryExists && st.integration.desktopEntryValid) {
                m_desktopEntryValue->setText(
                    QStringLiteral("OK — %1").arg(st.integration.desktopFilePath));
            } else if (st.integration.desktopEntryExists && !st.integration.desktopEntryValid) {
                m_desktopEntryValue->setText(
                    QStringLiteral("Outdated Exec path — %1 (click Recreate Integration)")
                        .arg(st.integration.desktopFilePath));
            } else {
                m_desktopEntryValue->setText(
                    QStringLiteral("Missing — %1 (click Recreate Integration)")
                        .arg(st.integration.desktopFilePath));
            }

            if (st.integration.iconExists) {
                m_iconValue->setText(QStringLiteral("OK — %1").arg(st.integration.iconFilePath));
            } else {
                m_iconValue->setText(
                    QStringLiteral("Missing — %1 (click Recreate Integration)")
                        .arg(st.integration.iconFilePath));
            }
        }
    } else {
        const QString loc = st.installPath.isEmpty()
                                ? m_manager->paths().compatToolInstallDir(st.spec.installFolder)
                                : st.installPath;
        m_locationValue->setText(st.installed ? loc : QStringLiteral("%1 (not installed yet)").arg(loc));
        m_installForm->setRowVisible(m_desktopEntryValue, false);
        m_installForm->setRowVisible(m_iconValue, false);
        m_installForm->setRowVisible(m_depsValue, false);
        m_installForm->setRowVisible(m_compatNoteValue, true);
        m_compatNoteValue->setText(st.spec.compatToolDisplayName);
    }

    const QString repoUrl = QStringLiteral("https://github.com/%1").arg(st.spec.githubRepo);
    m_repoValue->setText(
        QStringLiteral("<a href=\"%1\">%2</a>").arg(repoUrl, st.spec.githubRepo));
}

} // namespace tu
