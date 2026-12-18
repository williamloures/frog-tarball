#include "gui/AppDetailWidget.h"

#include "core/DesktopIntegration.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QVBoxLayout>

namespace tu {

namespace {

QString formatReleaseHtml(const std::optional<ReleaseInfo>& rel,
                          const QString& suffix = QString()) {
    if (!rel.has_value()) {
        return QStringLiteral("—");
    }
    const QString escapedTag = rel->tag.toHtmlEscaped();
    QString head;
    if (!rel->htmlUrl.isEmpty()) {
        head = QStringLiteral("<a href=\"%1\">%2</a>")
                   .arg(rel->htmlUrl.toHtmlEscaped(), escapedTag);
    } else {
        head = escapedTag;
    }

    QString meta;
    if (!rel->dateStr.isEmpty()) {
        meta = rel->ageStr.isEmpty()
                   ? QStringLiteral(" (%1)").arg(rel->dateStr.toHtmlEscaped())
                   : QStringLiteral(" (%1, %2)").arg(rel->dateStr.toHtmlEscaped(), rel->ageStr.toHtmlEscaped());
    }
    return head + meta + suffix.toHtmlEscaped();
}

QLabel* makeSelectableLabel(QWidget* parent) {
    auto* lbl = new QLabel(QStringLiteral("—"), parent);
    lbl->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    lbl->setWordWrap(true);
    lbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    lbl->setMinimumWidth(0);
    return lbl;
}

QLabel* makeLinkLabel(QWidget* parent) {
    auto* lbl = new QLabel(QStringLiteral("—"), parent);
    lbl->setOpenExternalLinks(false);
    lbl->setTextFormat(Qt::RichText);
    lbl->setTextInteractionFlags(Qt::LinksAccessibleByMouse |
                                 Qt::LinksAccessibleByKeyboard |
                                 Qt::TextSelectableByMouse);
    lbl->setWordWrap(true);
    lbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    lbl->setMinimumWidth(0);
    return lbl;
}

QIcon healthOkIcon() {
    return GuiTheme::themedIcon(QStringLiteral("emblem-checked"),
                                QStringLiteral("dialog-ok-apply"));
}

QIcon healthWarnIcon() {
    return GuiTheme::severityIcon(BannerSeverity::Warning);
}

QIcon healthErrorIcon() {
    return GuiTheme::severityIcon(BannerSeverity::Error);
}

QIcon healthInfoIcon() {
    return GuiTheme::severityIcon(BannerSeverity::Info);
}

} // namespace

AppDetailWidget::AppDetailWidget(const AppManager* manager, QWidget* parent)
    : QWidget(parent), m_manager(manager) {
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(18, 16, 18, 16);
    rootLayout->setSpacing(14);

    // --- Header row: 48x48 IconWidget + title/badge/summary + Releases button ---
    auto* headerLayout = new QHBoxLayout();
    headerLayout->setSpacing(14);

    m_iconWidget = new IconWidget(48, this);
    headerLayout->addWidget(m_iconWidget, 0, Qt::AlignTop);

    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(3);

    auto* titleRow = new QHBoxLayout();
    titleRow->setSpacing(8);
    m_titleLabel = new QLabel(this);
    QFont titleFont = GuiTheme::scaleFont(m_titleLabel->font(), 4.0);
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);
    titleRow->addWidget(m_titleLabel);

    m_channelBadge = new StatusBadge(this);
    titleRow->addWidget(m_channelBadge, 0, Qt::AlignVCenter);
    titleRow->addStretch();
    titleCol->addLayout(titleRow);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_summaryLabel->setMinimumWidth(0);
    updateSummaryPalette();
    titleCol->addWidget(m_summaryLabel);

    headerLayout->addLayout(titleCol, 1);

    m_releasesBtn = new QPushButton(QStringLiteral("Releases"), this);
    m_releasesBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("internet-web-browser")));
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

    // --- Uniform QPushButton Action Bar (Simple by default, powerful in Manage) ---
    m_actionBar = new QWidget(this);
    auto* actLayout = new QHBoxLayout(m_actionBar);
    actLayout->setContentsMargins(0, 0, 0, 0);
    actLayout->setSpacing(8);

    m_installSelfBtn = new QPushButton(QStringLiteral("Install to Apps Folder"), m_actionBar);
    m_installSelfBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("download"),
                                                   QStringLiteral("folder-download")));
    connect(m_installSelfBtn, &QPushButton::clicked, this, &AppDetailWidget::installSelfRequested);

    m_installStableBtn = new QPushButton(QStringLiteral("Install"), m_actionBar);
    m_installStableBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("download"),
                                                     QStringLiteral("folder-download")));
    connect(m_installStableBtn, &QPushButton::clicked, this,
            [this]() { emit installStableRequested(m_currentAppId); });

    m_updateBtn = new QPushButton(QStringLiteral("Update"), m_actionBar);
    m_updateBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("system-software-update")));
    connect(m_updateBtn, &QPushButton::clicked, this,
            [this]() { emit updateRequested(m_currentAppId); });

    m_launchBtn = new QPushButton(QStringLiteral("Launch"), m_actionBar);
    m_launchBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("media-playback-start"),
                                              QStringLiteral("system-run")));
    connect(m_launchBtn, &QPushButton::clicked, this,
            [this]() { emit launchRequested(m_currentAppId); });

    m_moveToStableBtn = new QPushButton(QStringLiteral("Switch to Stable"), m_actionBar);
    m_moveToStableBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("go-previous")));
    connect(m_moveToStableBtn, &QPushButton::clicked, this,
            [this]() { emit moveToStableRequested(m_currentAppId); });

    m_repairBtn = new QPushButton(QStringLiteral("Repair App Launcher"), m_actionBar);
    m_repairBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("tools-wizard"),
                                              QStringLiteral("preferences-desktop")));
    connect(m_repairBtn, &QPushButton::clicked, this, [this]() {
        if (m_repairIsCompatVdf) {
            emit repairCompatVdfRequested(m_currentAppId);
        } else {
            emit recreateIntegrationRequested(m_currentAppId);
        }
    });

    m_manageBtn = new QPushButton(QStringLiteral("Manage"), m_actionBar);
    m_manageBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("configure"),
                                              QStringLiteral("preferences-system")));
    m_manageBtn->setAccessibleName(QStringLiteral("Manage application"));

    m_manageMenu = new QMenu(m_manageBtn);
    m_installSelfAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("download"), QStringLiteral("folder-download")),
        QStringLiteral("Install Running Copy to Apps Folder"),
        this, &AppDetailWidget::installSelfRequested);
    m_launchAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("media-playback-start"), QStringLiteral("system-run")),
        QStringLiteral("Launch"),
        this, [this]() { emit launchRequested(m_currentAppId); });
    m_installPreAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("applications-development")),
        QStringLiteral("Install Pre-release..."),
        this, [this]() { emit installPreReleaseRequested(m_currentAppId); });
    m_moveToPreAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("go-next")),
        QStringLiteral("Switch to Pre-release..."),
        this, [this]() { emit moveToPreReleaseRequested(m_currentAppId); });
    m_moveToStableAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("go-previous")),
        QStringLiteral("Switch to Stable..."),
        this, [this]() { emit moveToStableRequested(m_currentAppId); });
    m_recreateLauncherAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("tools-wizard"), QStringLiteral("preferences-desktop")),
        QStringLiteral("Repair App Launcher"),
        this, [this]() { emit recreateIntegrationRequested(m_currentAppId); });
    m_repairVdfAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("tools-wizard"), QStringLiteral("preferences-desktop")),
        QStringLiteral("Repair Steam Tool Entry"),
        this, [this]() { emit repairCompatVdfRequested(m_currentAppId); });
    m_checkDepsAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("dialog-information")),
        QStringLiteral("Check Dependencies"),
        this, [this]() { emit checkDependenciesRequested(m_currentAppId); });
    m_openFolderAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("folder-open")),
        QStringLiteral("Open Install Folder"),
        this, [this]() { emit openInstallFolderRequested(m_currentAppId); });
    m_checkAppAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("view-refresh")),
        QStringLiteral("Check for Updates"),
        this, [this]() { emit checkAppRequested(m_currentAppId); });
    m_destructiveSep = m_manageMenu->addSeparator();
    m_uninstallAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("edit-delete")),
        QStringLiteral("Uninstall..."),
        this, [this]() { emit uninstallRequested(m_currentAppId); });
    m_cleanAct = m_manageMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("edit-clear-all"), QStringLiteral("edit-clear")),
        QStringLiteral("Remove App & Data..."),
        this, [this]() { emit cleanRequested(m_currentAppId); });
    m_manageBtn->setMenu(m_manageMenu);

    actLayout->addWidget(m_installSelfBtn);
    actLayout->addWidget(m_installStableBtn);
    actLayout->addWidget(m_updateBtn);
    actLayout->addWidget(m_launchBtn);
    actLayout->addWidget(m_moveToStableBtn);
    actLayout->addWidget(m_repairBtn);
    actLayout->addStretch();
    actLayout->addWidget(m_manageBtn);
    rootLayout->addWidget(m_actionBar);

    // --- Busy Progress Row (two clean lines so filenames never clip mid-letter) ---
    m_progressRow = new QWidget(this);
    auto* progVBox = new QVBoxLayout(m_progressRow);
    progVBox->setContentsMargins(0, 0, 0, 0);
    progVBox->setSpacing(4);

    auto* progTop = new QHBoxLayout();
    progTop->setContentsMargins(0, 0, 0, 0);
    progTop->setSpacing(10);

    m_progressBar = new QProgressBar(m_progressRow);
    m_progressBar->setMinimumWidth(180);
    m_progressBar->setMaximumHeight(18);
    m_progressBar->setAccessibleName(QStringLiteral("Operation progress"));
    progTop->addWidget(m_progressBar, 1);

    m_cancelBtn = new QPushButton(QStringLiteral("Cancel"), m_progressRow);
    m_cancelBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("process-stop")));
    connect(m_cancelBtn, &QPushButton::clicked, this,
            [this]() { emit cancelRequested(m_currentAppId); });
    progTop->addWidget(m_cancelBtn);

    progVBox->addLayout(progTop);

    m_progressLabel = new ElidedLabel(m_progressRow);
    progVBox->addWidget(m_progressLabel);

    m_progressRow->setVisible(false);
    rootLayout->addWidget(m_progressRow);

    // --- Actionable Inline Error Banner ---
    m_errorBanner = new InlineBanner(BannerSeverity::Error, this);
    auto* retryBtn = m_errorBanner->addActionButton(
        QStringLiteral("Retry"), GuiTheme::themedIcon(QStringLiteral("view-refresh")));
    connect(retryBtn, &QPushButton::clicked, this, [this]() {
        emit checkAppRequested(m_currentAppId);
    });
    auto* logBtn = m_errorBanner->addActionButton(
        QStringLiteral("Activity Log"),
        GuiTheme::themedIcon(QStringLiteral("utilities-log-viewer"), QStringLiteral("text-x-generic")));
    connect(logBtn, &QPushButton::clicked, this, &AppDetailWidget::openActivityLogRequested);
    auto* dismissErrBtn = m_errorBanner->addActionButton(QStringLiteral("Dismiss"));
    connect(dismissErrBtn, &QPushButton::clicked, this, [this]() {
        emit dismissErrorRequested(m_currentAppId);
    });
    m_errorBanner->setVisible(false);
    rootLayout->addWidget(m_errorBanner);

    // --- Actionable Dependency Warning Banner ---
    m_depWarningBanner = new InlineBanner(BannerSeverity::Warning, this);
    auto* recheckDepsBtn = m_depWarningBanner->addActionButton(
        QStringLiteral("Re-check"), GuiTheme::themedIcon(QStringLiteral("view-refresh")));
    connect(recheckDepsBtn, &QPushButton::clicked, this, [this]() {
        emit checkDependenciesRequested(m_currentAppId);
    });
    auto* copyDepsBtn = m_depWarningBanner->addActionButton(
        QStringLiteral("Copy"), GuiTheme::themedIcon(QStringLiteral("edit-copy")));
    connect(copyDepsBtn, &QPushButton::clicked, this, [this]() {
        if (!m_lastDepSummary.isEmpty()) {
            if (QClipboard* cb = QApplication::clipboard()) {
                cb->setText(m_lastDepSummary);
            }
        }
    });
    m_depWarningBanner->setVisible(false);
    rootLayout->addWidget(m_depWarningBanner);

    // --- Contextual Info / Hardware Advisory Banner (Steam restart / x86_64-v3 notice) ---
    m_infoBanner = new InlineBanner(BannerSeverity::Info, this);
    m_infoDismissBtn = m_infoBanner->addActionButton(QStringLiteral("Dismiss"));
    connect(m_infoDismissBtn, &QPushButton::clicked, this, [this]() {
        m_steamRestartNotices.remove(m_currentAppId);
        if (m_manager) {
            if (const AppState* st = m_manager->stateFor(m_currentAppId)) {
                refreshInfoBanner(*st);
                return;
            }
        }
        m_infoBanner->setVisible(false);
    });
    m_infoBanner->setVisible(false);
    rootLayout->addWidget(m_infoBanner);

    // --- Group 1: Releases (flat QGroupBox preserves AT-SPI landmarks without heavy borders) ---
    auto* releasesGroup = new QGroupBox(QStringLiteral("Releases"), this);
    releasesGroup->setFlat(true);
    m_releasesForm = new QFormLayout(releasesGroup);
    m_releasesForm->setContentsMargins(4, 8, 4, 4);
    m_releasesForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_releasesForm->setRowWrapPolicy(QFormLayout::DontWrapRows);
    m_releasesForm->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    m_releasesForm->setHorizontalSpacing(14);
    m_releasesForm->setVerticalSpacing(6);

    m_installedValue = makeSelectableLabel(releasesGroup);
    m_stableValue = makeLinkLabel(releasesGroup);
    connect(m_stableValue, &QLabel::linkActivated, this, &AppDetailWidget::openReleasesRequested);
    m_preKeyLabel = new QLabel(QStringLiteral("Latest Pre-release:"), releasesGroup);
    m_preValue = makeLinkLabel(releasesGroup);
    connect(m_preValue, &QLabel::linkActivated, this, &AppDetailWidget::openReleasesRequested);
    m_statusValue = makeSelectableLabel(releasesGroup);

    m_releasesForm->addRow(QStringLiteral("Installed:"), m_installedValue);
    m_releasesForm->addRow(QStringLiteral("Latest Stable:"), m_stableValue);
    m_releasesForm->addRow(m_preKeyLabel, m_preValue);
    m_releasesForm->addRow(QStringLiteral("Status:"), m_statusValue);
    rootLayout->addWidget(releasesGroup);

    // --- Group 2: Installation (flat QGroupBox) ---
    auto* installGroup = new QGroupBox(QStringLiteral("Installation"), this);
    installGroup->setFlat(true);
    m_installForm = new QFormLayout(installGroup);
    m_installForm->setContentsMargins(4, 8, 4, 4);
    m_installForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_installForm->setRowWrapPolicy(QFormLayout::DontWrapRows);
    m_installForm->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    m_installForm->setHorizontalSpacing(14);
    m_installForm->setVerticalSpacing(6);

    m_locationValue = new ElidedPathLabel(installGroup);
    m_launcherKey = new QLabel(QStringLiteral("App Launcher:"), installGroup);
    m_launcherValue = new ElidedPathLabel(installGroup);
    m_iconKey = new QLabel(QStringLiteral("Launcher Icon:"), installGroup);
    m_iconValue = new ElidedPathLabel(installGroup);
    m_depsKey = new QLabel(QStringLiteral("Shared Libraries:"), installGroup);
    m_depsValue = new ElidedPathLabel(installGroup);
    m_compatKey = new QLabel(QStringLiteral("Steam Tool Name:"), installGroup);
    m_compatValue = makeSelectableLabel(installGroup);
    m_compatHintLabel = new QLabel(installGroup);
    m_compatHintLabel->setWordWrap(true);
    m_compatHintLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_compatHintLabel->setMinimumWidth(0);

    m_repoValue = makeLinkLabel(installGroup);
    connect(m_repoValue, &QLabel::linkActivated, this, &AppDetailWidget::openReleasesRequested);

    m_installForm->addRow(QStringLiteral("Install Path:"), m_locationValue);
    m_installForm->addRow(m_launcherKey, m_launcherValue);
    m_installForm->addRow(m_iconKey, m_iconValue);
    m_installForm->addRow(m_depsKey, m_depsValue);
    m_installForm->addRow(m_compatKey, m_compatValue);
    m_installForm->addRow(QString(), m_compatHintLabel);
    m_installForm->addRow(QStringLiteral("Repository:"), m_repoValue);
    rootLayout->addWidget(installGroup);

    // --- Collapsed-by-default Build & Technical Details ---
    m_techSection = new CollapsibleSection(QStringLiteral("Build & Technical Details"), this);
    auto* techContainer = new QWidget(m_techSection);
    m_techForm = new QFormLayout(techContainer);
    m_techForm->setContentsMargins(12, 4, 4, 4);
    m_techForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_techForm->setRowWrapPolicy(QFormLayout::DontWrapRows);
    m_techForm->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
    m_techForm->setHorizontalSpacing(14);
    m_techForm->setVerticalSpacing(5);

    m_techAssetValue = new ElidedPathLabel(techContainer);
    m_techShaValue = new ElidedPathLabel(techContainer);
    m_techInstalledAtValue = makeSelectableLabel(techContainer);
    m_techElfKey = new QLabel(QStringLiteral("Inspected Binary:"), techContainer);
    m_techElfValue = makeSelectableLabel(techContainer);
    m_techVdfKeyLabel = new QLabel(QStringLiteral("Steam VDF Key:"), techContainer);
    m_techVdfKeyValue = makeSelectableLabel(techContainer);
    m_techProtonVerLabel = new QLabel(QStringLiteral("Proton Version File:"), techContainer);
    m_techProtonVerValue = makeSelectableLabel(techContainer);
    m_techVdfStatusLabel = new QLabel(QStringLiteral("Steam VDF Status:"), techContainer);
    m_techVdfStatusValue = makeSelectableLabel(techContainer);

    m_techForm->addRow(QStringLiteral("Installed Archive:"), m_techAssetValue);
    m_techForm->addRow(QStringLiteral("SHA-256 Digest:"), m_techShaValue);
    m_techForm->addRow(QStringLiteral("Installed At:"), m_techInstalledAtValue);
    m_techForm->addRow(m_techElfKey, m_techElfValue);
    m_techForm->addRow(m_techVdfKeyLabel, m_techVdfKeyValue);
    m_techForm->addRow(m_techProtonVerLabel, m_techProtonVerValue);
    m_techForm->addRow(m_techVdfStatusLabel, m_techVdfStatusValue);

    m_techSection->setContentWidget(techContainer);
    connect(m_techSection, &CollapsibleSection::toggled, this, &AppDetailWidget::technicalDetailsToggled);
    rootLayout->addWidget(m_techSection);

    rootLayout->addStretch();
    updateSummaryPalette();
}

int AppDetailWidget::recommendedMinimumWidth() const {
    // At most 2-3 concise buttons sit on the action bar simultaneously
    return 460;
}

void AppDetailWidget::updateSummaryPalette() {
    const QColor muted = GuiTheme::mutedForeground(palette());
    QPalette dimPal = m_summaryLabel->palette();
    dimPal.setColor(QPalette::WindowText, muted);
    m_summaryLabel->setPalette(dimPal);
    if (m_compatHintLabel) {
        m_compatHintLabel->setPalette(dimPal);
    }
}

void AppDetailWidget::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        updateSummaryPalette();
    }
}

void AppDetailWidget::refreshIcon() {
    if (!m_manager || m_currentAppId.isEmpty()) {
        return;
    }
    if (const AppState* st = m_manager->stateFor(m_currentAppId)) {
        m_iconWidget->setIcon(GuiTheme::resolveAppIcon(st->spec, m_manager),
                              st->spec.kind == AppKind::SteamCompatTool);
    }
}

void AppDetailWidget::showSteamRestartNotice(const QString& appDisplayName) {
    if (m_currentAppId.isEmpty()) {
        return;
    }
    m_steamRestartNotices.insert(
        m_currentAppId,
        QStringLiteral("Restart Steam to apply changes to %1.").arg(appDisplayName));
    if (m_manager) {
        if (const AppState* st = m_manager->stateFor(m_currentAppId)) {
            refreshInfoBanner(*st);
        }
    }
}

void AppDetailWidget::setTechnicalDetailsExpanded(bool expanded) {
    m_techSection->setExpanded(expanded);
}

bool AppDetailWidget::isTechnicalDetailsExpanded() const {
    return m_techSection->isExpanded();
}

void AppDetailWidget::focusPrimaryAction() {
    if (m_progressRow->isVisible() && m_cancelBtn->isEnabled()) {
        m_cancelBtn->setFocus(Qt::OtherFocusReason);
        return;
    }
    const QList<QPushButton*> candidates = {
        m_installSelfBtn, m_updateBtn, m_installStableBtn, m_launchBtn,
        m_moveToStableBtn, m_repairBtn, m_manageBtn
    };
    for (QPushButton* btn : candidates) {
        if (btn && btn->isVisible() && btn->isEnabled()) {
            btn->setFocus(Qt::OtherFocusReason);
            return;
        }
    }
}

void AppDetailWidget::updateProgress(int progressPercent, const QString& status) {
    if (progressPercent < 0) {
        m_progressBar->setRange(0, 0);
    } else {
        m_progressBar->setRange(0, 100);
        m_progressBar->setValue(progressPercent);
    }
    m_progressLabel->setFullText(status, Qt::ElideMiddle);
    m_progressBar->setAccessibleDescription(status);
    m_statusValue->setText(status.isEmpty() ? QStringLiteral("Working...") : status);
}

void AppDetailWidget::refreshInfoBanner(const AppState& st) {
    if (st.busy) {
        m_infoBanner->setVisible(false);
        return;
    }
    if (st.spec.id == QStringLiteral("proton-cachyos") && !AppManager::hostSupportsX86_64V3()) {
        m_infoBanner->setSeverity(BannerSeverity::Warning);
        m_infoBanner->setText(
            QStringLiteral("This CPU does not report x86_64-v3 (AVX2) support. "
                           "Proton-CachyOS (x86_64-v3) may crash on this PC — use Proton-GE instead."));
        m_infoDismissBtn->setVisible(false);
        m_infoBanner->setVisible(true);
        return;
    }
    const QString notice = m_steamRestartNotices.value(st.spec.id);
    if (!notice.isEmpty()) {
        m_infoBanner->setSeverity(BannerSeverity::Info);
        m_infoBanner->setText(notice);
        m_infoDismissBtn->setVisible(true);
        m_infoBanner->setVisible(true);
        return;
    }
    m_infoBanner->setVisible(false);
}

void AppDetailWidget::setAppState(const AppState& st) {
    const bool sameApp = (m_currentAppId == st.spec.id);
    const QWidget* focused = QApplication::focusWidget();
    const bool hadActionFocus = focused && m_actionBar->isAncestorOf(focused);
    const bool hadCancelFocus = (focused == m_cancelBtn);

    m_currentAppId = st.spec.id;
    m_releasesUrl = QStringLiteral("https://github.com/%1/releases").arg(st.spec.githubRepo);

    // Header
    m_iconWidget->setIcon(GuiTheme::resolveAppIcon(st.spec, m_manager),
                          st.spec.kind == AppKind::SteamCompatTool);
    m_titleLabel->setText(st.spec.displayName);
    m_summaryLabel->setText(st.spec.summary);
    m_releasesBtn->setToolTip(QStringLiteral("Open all %1 releases on GitHub").arg(st.spec.displayName));

    if (!st.installed) {
        m_channelBadge->setBadge(QStringLiteral("Not Installed"), BadgeTone::Neutral);
    } else if (st.installedIsPreRelease) {
        m_channelBadge->setBadge(QStringLiteral("Pre-release"), BadgeTone::PreRelease);
    } else {
        m_channelBadge->setBadge(QStringLiteral("Stable"), BadgeTone::Success);
    }

    // Busy vs Normal action bar + clean focus handoff
    m_actionBar->setVisible(!st.busy);
    m_progressRow->setVisible(st.busy);
    if (st.busy) {
        updateProgress(st.progressPercent, st.operationStatus);
        if (sameApp && !m_wasBusy && hadActionFocus) {
            m_cancelBtn->setFocus(Qt::OtherFocusReason);
        }
    } else if (sameApp && m_wasBusy && hadCancelFocus) {
        focusPrimaryAction();
    }
    m_wasBusy = st.busy;

    // Unified self-app onboarding vs standard app actions
    const SelfIntegrationState selfState =
        (st.spec.isSelfApp && m_manager && !m_manager->paths().isSandboxed)
            ? m_manager->selfIntegrationState()
            : SelfIntegrationState::Integrated;
    const bool showSelfInstallCta =
        st.spec.isSelfApp &&
        (selfState == SelfIntegrationState::NotInstalled ||
         selfState == SelfIntegrationState::RunningOtherCopy);

    m_installSelfBtn->setVisible(showSelfInstallCta);
    m_installSelfBtn->setEnabled(!st.busy);
    if (selfState == SelfIntegrationState::RunningOtherCopy) {
        m_installSelfBtn->setText(QStringLiteral("Replace with Running Copy"));
        m_installSelfBtn->setToolTip(QStringLiteral("Copy this running Frog Tarball binary into your apps folder and refresh its app launcher"));
    } else {
        m_installSelfBtn->setText(QStringLiteral("Install to Apps Folder"));
        m_installSelfBtn->setToolTip(QStringLiteral("Copy Frog Tarball to your apps folder and add it to your app menu"));
    }

    const bool showInstall = !st.installed && !showSelfInstallCta;
    m_installStableBtn->setVisible(showInstall);
    m_installStableBtn->setEnabled(st.canInstallStable());
    m_installStableBtn->setText(QStringLiteral("Install"));
    m_installStableBtn->setToolTip(
        st.latestStable.has_value()
            ? QStringLiteral("Install latest stable release (%1)").arg(st.latestStable->tag)
            : QStringLiteral("Install latest stable release"));

    const bool showUpdate = st.installed && st.hasUpdate() && !showSelfInstallCta;
    m_updateBtn->setVisible(showUpdate);
    m_updateBtn->setEnabled(showUpdate && !st.busy && !st.checking);
    m_updateBtn->setText(QStringLiteral("Update"));
    if (const auto target = st.updateTarget(); target.has_value()) {
        m_updateBtn->setToolTip(QStringLiteral("Update to %1").arg(target->tag));
    } else {
        m_updateBtn->setToolTip(QString());
    }

    const bool showLaunchBtn = st.canLaunch() && !showUpdate;
    m_launchBtn->setVisible(showLaunchBtn);
    m_launchBtn->setEnabled(st.canLaunch());
    m_launchBtn->setToolTip(QStringLiteral("Launch %1").arg(st.spec.displayName));

    // Keep Switch to Stable directly accessible as a 1-click rollback hatch when on Pre-release
    const bool showMoveToStable = st.installed && st.installedIsPreRelease;
    m_moveToStableBtn->setVisible(showMoveToStable);
    m_moveToStableBtn->setEnabled(st.canMoveToStable());
    m_moveToStableBtn->setText(QStringLiteral("Switch to Stable"));
    m_moveToStableBtn->setToolTip(
        st.latestStable.has_value()
            ? QStringLiteral("Switch to stable release %1").arg(st.latestStable->tag)
            : QStringLiteral("Switch to stable release"));

    // Contextual repair/update CTA (only visible when launcher/icon is broken or outdated, or Steam VDF drifted)
    const bool brokenLauncher =
        st.installed && st.spec.kind == AppKind::DesktopApp && !st.integration.isComplete() && !showSelfInstallCta;
    const bool outdatedLauncher =
        st.installed && st.spec.kind == AppKind::DesktopApp && st.integration.isOutdated() && !showSelfInstallCta;
    const bool brokenVdf =
        st.installed && st.spec.kind == AppKind::SteamCompatTool && !st.compatVdfValid;
    m_repairIsCompatVdf = brokenVdf;
    m_repairBtn->setVisible(brokenLauncher || outdatedLauncher || brokenVdf);
    if (brokenVdf) {
        m_repairBtn->setText(QStringLiteral("Repair Steam Tool Entry"));
        m_repairBtn->setToolTip(QStringLiteral("Rewrite compatibilitytool.vdf so Steam recognizes this rolling Proton folder"));
        m_repairBtn->setEnabled(st.canRepairCompatVdf());
    } else if (brokenLauncher) {
        m_repairBtn->setText(QStringLiteral("Repair App Launcher"));
        m_repairBtn->setToolTip(QStringLiteral("Rebuild the app menu launcher and icon, then refresh desktop caches"));
        m_repairBtn->setEnabled(st.canRecreateIntegration());
    } else {
        m_repairBtn->setText(QStringLiteral("Update App Launcher"));
        m_repairBtn->setToolTip(QStringLiteral("Update the app menu launcher and icon to the latest metadata and artwork"));
        m_repairBtn->setEnabled(st.canRecreateIntegration());
    }

    // Manage dropdown menu (progressive disclosure for secondary & destructive actions)
    const bool showSelfInManage =
        st.spec.isSelfApp && m_manager && !m_manager->paths().isSandboxed &&
        selfState != SelfIntegrationState::Integrated;
    m_installSelfAct->setVisible(showSelfInManage);
    m_installSelfAct->setText(
        (selfState == SelfIntegrationState::LauncherMissing || selfState == SelfIntegrationState::LauncherOutdated)
            ? QStringLiteral("Add to App Menu")
            : QStringLiteral("Install Running Copy to Apps Folder"));

    m_launchAct->setVisible(st.spec.kind == AppKind::DesktopApp && !st.spec.isSelfApp);
    m_launchAct->setEnabled(st.canLaunch());

    const bool showInstallPreInManage = !st.installed && st.spec.trackPreReleases;
    m_installPreAct->setVisible(showInstallPreInManage);
    m_installPreAct->setEnabled(st.canInstallPreRelease());
    m_installPreAct->setText(
        st.latestPreRelease.has_value()
            ? QStringLiteral("Install Pre-release (%1)...").arg(st.latestPreRelease->tag)
            : QStringLiteral("Install Pre-release..."));

    const bool showMoveToPreInManage =
        st.installed && !st.installedIsPreRelease && st.spec.trackPreReleases;
    m_moveToPreAct->setVisible(showMoveToPreInManage);
    m_moveToPreAct->setEnabled(st.canMoveToPreRelease());
    if (st.latestPreRelease.has_value()) {
        const QString suffix = st.preReleaseIsAheadOfStable()
                                   ? QString()
                                   : QStringLiteral(" (older than stable)");
        m_moveToPreAct->setText(
            QStringLiteral("Switch to Pre-release (%1)%2...").arg(st.latestPreRelease->tag, suffix));
    } else {
        m_moveToPreAct->setText(QStringLiteral("Switch to Pre-release..."));
    }

    m_moveToStableAct->setVisible(st.installed && st.installedIsPreRelease);
    m_moveToStableAct->setEnabled(st.canMoveToStable());
    m_moveToStableAct->setText(
        st.latestStable.has_value()
            ? QStringLiteral("Switch to Stable (%1)...").arg(st.latestStable->tag)
            : QStringLiteral("Switch to Stable..."));

    m_recreateLauncherAct->setVisible(st.spec.kind == AppKind::DesktopApp);
    m_recreateLauncherAct->setEnabled(st.canRecreateIntegration());

    m_repairVdfAct->setVisible(st.spec.kind == AppKind::SteamCompatTool);
    m_repairVdfAct->setEnabled(st.canRepairCompatVdf());

    m_checkDepsAct->setVisible(st.spec.kind == AppKind::DesktopApp && st.spec.checkSharedLibs);
    m_checkDepsAct->setEnabled(st.canCheckDependencies());

    m_openFolderAct->setEnabled(st.installed && !st.installPath.isEmpty());
    m_checkAppAct->setEnabled(!st.checking && !st.busy);

    const bool showUninstall = st.canUninstall();
    const bool showClean = st.hasDistinctCleanAction();
    m_destructiveSep->setVisible(showUninstall || showClean);
    m_uninstallAct->setVisible(st.installed);
    m_uninstallAct->setEnabled(showUninstall);
    m_cleanAct->setVisible(showClean);
    m_cleanAct->setEnabled(showClean);
    m_cleanAct->setText(st.installed ? QStringLiteral("Remove App & Data...")
                                     : QStringLiteral("Remove Leftover Data..."));

    // Error notice
    QString errMsg;
    if (!st.busy) {
        if (!st.lastError.isEmpty()) {
            errMsg = st.lastError;
        } else if (st.fetchError && !st.fetchErrorMessage.isEmpty()) {
            errMsg = QStringLiteral("Couldn't check releases: %1").arg(st.fetchErrorMessage);
        }
    }
    m_errorBanner->setVisible(!errMsg.isEmpty());
    m_errorBanner->setText(errMsg);

    // Advisory dependency warning banner
    const bool showDepWarn = !st.busy && st.installed &&
                             st.spec.kind == AppKind::DesktopApp && st.spec.checkSharedLibs &&
                             st.depCheck.checked && st.depCheck.hasIssues();
    m_depWarningBanner->setVisible(showDepWarn);
    if (showDepWarn) {
        m_lastDepSummary = st.depCheck.summaryText();
        m_depWarningBanner->setText(
            QStringLiteral("Missing system libraries: %1. Install them with your distro's package manager, then re-check.")
                .arg(m_lastDepSummary));
    } else {
        m_lastDepSummary.clear();
    }

    refreshInfoBanner(st);

    // Releases group (keep previously known tags visible during Refresh to avoid flicker)
    if (!st.installed) {
        m_installedValue->setText(QStringLiteral("Not installed"));
    } else {
        const QString ver = st.installedVersion.isEmpty() ? QStringLiteral("Unknown") : st.installedVersion;
        const QString ch = st.installedIsPreRelease ? QStringLiteral("pre-release") : QStringLiteral("stable");
        m_installedValue->setText(QStringLiteral("%1 (%2)").arg(ver, ch));
    }

    if (st.checking) {
        m_stableValue->setText(st.latestStable.has_value()
                                   ? formatReleaseHtml(st.latestStable, QStringLiteral(" · checking..."))
                                   : QStringLiteral("Checking..."));
        m_preValue->setText(st.latestPreRelease.has_value()
                                ? formatReleaseHtml(st.latestPreRelease, QStringLiteral(" · checking..."))
                                : QStringLiteral("Checking..."));
    } else if (st.fetchError) {
        m_stableValue->setText(st.latestStable.has_value()
                                   ? formatReleaseHtml(st.latestStable, QStringLiteral(" (stale — check failed)"))
                                   : QStringLiteral("Check failed"));
        m_preValue->setText(st.latestPreRelease.has_value()
                                ? formatReleaseHtml(st.latestPreRelease, QStringLiteral(" (stale — check failed)"))
                                : QStringLiteral("Check failed"));
    } else {
        m_stableValue->setText(formatReleaseHtml(st.latestStable));
        const QString preSuffix = (st.latestPreRelease.has_value() && st.preReleaseIsAheadOfStable())
                                      ? QStringLiteral(" · newer than stable")
                                      : QString();
        m_preValue->setText(formatReleaseHtml(st.latestPreRelease, preSuffix));
    }

    m_releasesForm->setRowVisible(m_preValue, st.spec.trackPreReleases);
    m_statusValue->setText(st.statusSummary());

    // Installation group
    const bool isDesktop = (st.spec.kind == AppKind::DesktopApp);
    if (isDesktop) {
        const QString loc = st.installPath.isEmpty()
                                ? m_manager->paths().appInstallDir(st.spec.installFolder)
                                : st.installPath;
        m_locationValue->setPathInfo(
            st.installed ? QString() : QStringLiteral("Not installed yet — "),
            loc, QIcon(), loc);

        m_installForm->setRowVisible(m_launcherValue, true);
        m_installForm->setRowVisible(m_iconValue, true);
        const bool showDepsRow = st.installed && st.spec.checkSharedLibs;
        m_installForm->setRowVisible(m_depsValue, showDepsRow);
        m_installForm->setRowVisible(m_compatValue, false);
        m_installForm->setRowVisible(m_compatHintLabel, false);

        if (showDepsRow) {
            if (st.depChecking) {
                m_depsValue->setPathInfo(QStringLiteral("Checking..."), QString(), healthInfoIcon());
            } else if (!st.depCheck.error.isEmpty()) {
                m_depsValue->setPathInfo(QStringLiteral("Check failed — ") + st.depCheck.error,
                                         QString(), healthWarnIcon());
            } else if (!st.depCheck.lddAvailable) {
                m_depsValue->setPathInfo(QStringLiteral("Unavailable (ldd not found)"),
                                         QString(), healthInfoIcon());
            } else if (st.depCheck.skippedNotElf) {
                m_depsValue->setPathInfo(QStringLiteral("Not needed (launcher script)"),
                                         QString(), healthOkIcon());
            } else if (!st.depCheck.checked) {
                m_depsValue->setPathInfo(QStringLiteral("Not checked yet"),
                                         QString(), healthInfoIcon());
            } else if (st.depCheck.hasIssues()) {
                const QString issues = st.depCheck.summaryText();
                m_depsValue->setPathInfo(QStringLiteral("Missing: "), issues, healthWarnIcon(), issues);
            } else {
                m_depsValue->setPathInfo(QStringLiteral("OK — all libraries found"),
                                         QString(), healthOkIcon());
            }
        }

        if (!st.installed) {
            m_launcherValue->setPathInfo(
                st.integration.desktopEntryExists ? QStringLiteral("Leftover file — ")
                                                  : QStringLiteral("Not created yet — "),
                st.integration.desktopFilePath,
                st.integration.desktopEntryExists ? healthWarnIcon() : QIcon(),
                st.integration.desktopFilePath);
            m_iconValue->setPathInfo(
                st.integration.iconExists ? QStringLiteral("Leftover icon — ")
                                          : QStringLiteral("Not created yet — "),
                st.integration.iconFilePath,
                st.integration.iconExists ? healthWarnIcon() : QIcon(),
                st.integration.iconFilePath);
        } else {
            if (st.integration.desktopEntryExists && st.integration.desktopEntryValid) {
                if (st.integration.desktopEntryOutdated) {
                    m_launcherValue->setPathInfo(QStringLiteral("Update available — "),
                                                 st.integration.desktopFilePath,
                                                 healthInfoIcon(),
                                                 st.integration.desktopFilePath);
                } else {
                    m_launcherValue->setPathInfo(QStringLiteral("OK — "),
                                                 st.integration.desktopFilePath,
                                                 healthOkIcon(),
                                                 st.integration.desktopFilePath);
                }
            } else if (st.integration.desktopEntryExists && !st.integration.desktopEntryValid) {
                m_launcherValue->setPathInfo(QStringLiteral("Points to an old path — "),
                                             st.integration.desktopFilePath,
                                             healthWarnIcon(),
                                             st.integration.desktopFilePath);
            } else {
                m_launcherValue->setPathInfo(QStringLiteral("Missing — "),
                                             st.integration.desktopFilePath,
                                             healthErrorIcon(),
                                             st.integration.desktopFilePath);
            }

            if (st.integration.iconExists) {
                if (st.integration.iconOutdated) {
                    m_iconValue->setPathInfo(QStringLiteral("Update available — "),
                                             st.integration.iconFilePath,
                                             healthInfoIcon(),
                                             st.integration.iconFilePath);
                } else {
                    m_iconValue->setPathInfo(QStringLiteral("OK — "),
                                             st.integration.iconFilePath,
                                             healthOkIcon(),
                                             st.integration.iconFilePath);
                }
            } else {
                m_iconValue->setPathInfo(QStringLiteral("Missing — "),
                                         st.integration.iconFilePath,
                                         healthErrorIcon(),
                                         st.integration.iconFilePath);
            }
        }
    } else {
        const QString loc = st.installPath.isEmpty()
                                ? m_manager->paths().compatToolInstallDir(st.spec.installFolder)
                                : st.installPath;
        m_locationValue->setPathInfo(
            st.installed ? QString() : QStringLiteral("Not installed yet — "),
            loc, QIcon(), loc);
        m_installForm->setRowVisible(m_launcherValue, false);
        m_installForm->setRowVisible(m_iconValue, false);
        m_installForm->setRowVisible(m_depsValue, false);
        m_installForm->setRowVisible(m_compatValue, true);
        m_installForm->setRowVisible(m_compatHintLabel, true);
        m_compatValue->setText(st.spec.compatToolDisplayName);

        QString hint = QStringLiteral(
                           "How to use: Restart Steam, open a game's Properties → Compatibility, and select \"%1\". "
                           "Future updates apply automatically without re-selecting it per game.")
                           .arg(st.spec.compatToolDisplayName);
        if (st.spec.id == QStringLiteral("proton-cachyos")) {
            hint += QStringLiteral(
                " Requires an x86_64-v3 / AVX2 CPU (Intel Haswell, AMD Excavator, or most desktop PCs from ~2015 onward).");
        }
        m_compatHintLabel->setText(hint);
    }

    const QString repoUrl = QStringLiteral("https://github.com/%1").arg(st.spec.githubRepo);
    m_repoValue->setText(
        QStringLiteral("<a href=\"%1\">%2</a>").arg(repoUrl.toHtmlEscaped(), st.spec.githubRepo.toHtmlEscaped()));

    // Collapsible Build & Technical Details
    m_techAssetValue->setPathInfo(
        QString(),
        st.installedAsset.isEmpty() ? QStringLiteral("—") : st.installedAsset,
        QIcon(),
        st.installedAsset);

    if (!st.installed) {
        m_techShaValue->setPathInfo(QStringLiteral("—"), QString());
    } else if (st.installedSha256.isEmpty()) {
        m_techShaValue->setPathInfo(QStringLiteral("Not published by upstream"), QString());
    } else {
        m_techShaValue->setPathInfo(QString(), st.installedSha256, QIcon(), st.installedSha256);
    }

    if (!st.installedAtIso.isEmpty()) {
        const QDateTime dt = QDateTime::fromString(st.installedAtIso, Qt::ISODate).toLocalTime();
        m_techInstalledAtValue->setText(
            dt.isValid() ? dt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : st.installedAtIso);
    } else {
        m_techInstalledAtValue->setText(QStringLiteral("—"));
    }

    m_techForm->setRowVisible(m_techElfValue, isDesktop && st.spec.checkSharedLibs);
    m_techElfValue->setText(st.checkedElfRelPath.isEmpty() ? QStringLiteral("—") : st.checkedElfRelPath);

    m_techForm->setRowVisible(m_techVdfKeyValue, !isDesktop);
    m_techForm->setRowVisible(m_techProtonVerValue, !isDesktop);
    m_techForm->setRowVisible(m_techVdfStatusValue, !isDesktop);
    if (!isDesktop) {
        m_techVdfKeyValue->setText(st.spec.compatToolName);
        m_techProtonVerValue->setText(
            st.protonRawVersion.isEmpty() ? QStringLiteral("—") : st.protonRawVersion);
        if (!st.installed) {
            m_techVdfStatusValue->setText(QStringLiteral("Not installed"));
        } else {
            m_techVdfStatusValue->setText(
                st.compatVdfValid ? QStringLiteral("OK (matches rolling Steam ID)")
                                  : QStringLiteral("Needs repair (compatibilitytool.vdf drifted or missing)"));
        }
    }
}

} // namespace tu
