#include "gui/MainWindow.h"

#include "core/DesktopIntegration.h"
#include "gui/AppListDelegate.h"
#include "gui/SettingsDialog.h"

#include <QApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStatusBar>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>

namespace tu {

MainWindow::MainWindow(AppManager* manager, QWidget* parent)
    : QMainWindow(parent), m_manager(manager) {
    setWindowTitle(m_manager->paths().isSandboxed
                       ? QStringLiteral("Frog Tarball [SANDBOX]")
                       : QStringLiteral("Frog Tarball"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/frog-tarball.svg")));

    // --- Toolbar (focused, uncluttered: Refresh, Update All, Tools menu, Settings) ---
    auto* toolbar = addToolBar(QStringLiteral("Main"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    m_refreshAction = toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("view-refresh")),
        QStringLiteral("Refresh"),
        this, [this]() {
            statusBar()->showMessage(QStringLiteral("Checking GitHub releases..."));
            m_manager->checkAll();
        });
    m_refreshAction->setShortcut(QKeySequence::Refresh);
    m_refreshAction->setToolTip(QStringLiteral("Refresh local state and check GitHub releases (F5)"));

    m_updateAllAction = toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("system-software-update")),
        QStringLiteral("Update All"),
        this, &MainWindow::onUpdateAll);
    m_updateAllAction->setEnabled(false);

    toolbar->addSeparator();

    auto* toolsBtn = new QToolButton(toolbar);
    toolsBtn->setText(QStringLiteral("Tools"));
    toolsBtn->setIcon(QIcon::fromTheme(QStringLiteral("folder-open")));
    toolsBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolsBtn->setPopupMode(QToolButton::InstantPopup);

    auto* toolsMenu = new QMenu(toolsBtn);
    m_recreateAllAct = toolsMenu->addAction(
        QIcon::fromTheme(QStringLiteral("tools-wizard")),
        QStringLiteral("Recreate All Desktop Integrations"),
        this, &MainWindow::onRecreateAllIntegrations);
    toolsMenu->addSeparator();
    toolsMenu->addAction(
        QIcon::fromTheme(QStringLiteral("folder-open")),
        QStringLiteral("Open Apps Folder"),
        this, [this]() {
            QDir().mkpath(m_manager->paths().appsDir);
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_manager->paths().appsDir));
        });
    toolsMenu->addAction(
        QIcon::fromTheme(QStringLiteral("applications-games")),
        QStringLiteral("Open Proton Folder"),
        this, [this]() {
            QDir().mkpath(m_manager->paths().compatToolsDir);
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_manager->paths().compatToolsDir));
        });
    toolsMenu->addAction(
        QIcon::fromTheme(QStringLiteral("application-x-desktop")),
        QStringLiteral("Open Desktop Entries Folder"),
        this, [this]() {
            QDir().mkpath(m_manager->paths().desktopDir);
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_manager->paths().desktopDir));
        });
    toolsBtn->setMenu(toolsMenu);
    toolbar->addWidget(toolsBtn);

    m_settingsAction = toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("configure")),
        QStringLiteral("Settings"),
        this, &MainWindow::onOpenSettings);
    if (m_manager->paths().isSandboxed) {
        m_settingsAction->setEnabled(false);
        m_settingsAction->setToolTip(QStringLiteral("Disabled in --root sandbox mode"));
    }

    // --- Central Layout ---
    auto* central = new QWidget(this);
    auto* mainLayout = new QVBoxLayout(central);
    mainLayout->setContentsMargins(8, 8, 8, 6);
    mainLayout->setSpacing(8);

    if (m_manager->paths().isSandboxed) {
        auto* banner = new QFrame(central);
        banner->setFrameShape(QFrame::StyledPanel);
        banner->setStyleSheet(QStringLiteral(
            "QFrame { background-color: #4a3800; border: 1px solid #d4a017; border-radius: 4px; } "
            "QLabel { color: #ffe89e; font-weight: 600; }"));
        auto* bannerLayout = new QHBoxLayout(banner);
        bannerLayout->setContentsMargins(10, 5, 10, 5);
        auto* bannerLbl = new QLabel(
            QStringLiteral("SANDBOX MODE — Apps, configs, .desktop files, icons, and Proton tools are isolated to: %1")
                .arg(m_manager->paths().sandboxRoot),
            banner);
        bannerLbl->setWordWrap(true);
        bannerLayout->addWidget(bannerLbl);
        mainLayout->addWidget(banner);
    }

    // First-run / self-integration banner
    m_selfBanner = new QFrame(central);
    m_selfBanner->setFrameShape(QFrame::StyledPanel);
    m_selfBanner->setStyleSheet(QStringLiteral(
        "QFrame { background-color: #16324f; border: 1px solid #38bdf8; border-radius: 4px; } "
        "QLabel { color: #e0f2fe; font-weight: 500; }"));
    auto* selfLayout = new QHBoxLayout(m_selfBanner);
    selfLayout->setContentsMargins(10, 5, 10, 5);
    selfLayout->setSpacing(8);

    m_selfBannerLabel = new QLabel(m_selfBanner);
    m_selfBannerLabel->setWordWrap(true);
    selfLayout->addWidget(m_selfBannerLabel, 1);

    auto* installSelfBtn = new QPushButton(QStringLiteral("Install && Integrate Now"), m_selfBanner);
    connect(installSelfBtn, &QPushButton::clicked, this, &MainWindow::onInstallSelfNow);
    selfLayout->addWidget(installSelfBtn);

    auto* dismissBtn = new QPushButton(QStringLiteral("Dismiss"), m_selfBanner);
    connect(dismissBtn, &QPushButton::clicked, this, [this]() {
        m_selfBannerDismissed = true;
        m_selfBanner->setVisible(false);
    });
    selfLayout->addWidget(dismissBtn);

    m_selfBanner->setVisible(false);
    mainLayout->addWidget(m_selfBanner);

    // --- Master-Detail Splitter ---
    auto* splitter = new QSplitter(Qt::Horizontal, central);
    splitter->setChildrenCollapsible(false);

    // Left Pane: Compact Categorized List
    m_appTree = new QTreeWidget(splitter);
    m_appTree->setHeaderHidden(true);
    m_appTree->setRootIsDecorated(false);
    m_appTree->setItemsExpandable(false);
    m_appTree->setExpandsOnDoubleClick(false);
    m_appTree->setIndentation(0);
    m_appTree->setUniformRowHeights(false);
    m_appTree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_appTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_appTree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_appTree->setItemDelegate(new AppListDelegate(m_appTree));
    m_appTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_appTree->setMinimumWidth(250);

    connect(m_appTree, &QTreeWidget::currentItemChanged, this, &MainWindow::onCurrentItemChanged);
    connect(m_appTree, &QWidget::customContextMenuRequested, this, &MainWindow::onListContextMenu);

    // Right Pane: Scrollable Inspector & Contextual Actions
    auto* detailScroll = new QScrollArea(splitter);
    detailScroll->setWidgetResizable(true);
    detailScroll->setFrameShape(QFrame::StyledPanel);
    detailScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_detailWidget = new AppDetailWidget(m_manager, detailScroll);
    const int minDetailW = m_detailWidget->recommendedMinimumWidth();
    detailScroll->setMinimumWidth(minDetailW);
    connect(m_detailWidget, &AppDetailWidget::installStableRequested, this, &MainWindow::onInstallStable);
    connect(m_detailWidget, &AppDetailWidget::installPreReleaseRequested, this, &MainWindow::onInstallPreRelease);
    connect(m_detailWidget, &AppDetailWidget::updateRequested, this, &MainWindow::onUpdateApp);
    connect(m_detailWidget, &AppDetailWidget::moveToPreReleaseRequested, this, &MainWindow::onMoveToPreRelease);
    connect(m_detailWidget, &AppDetailWidget::moveToStableRequested, this, &MainWindow::onMoveToStable);
    connect(m_detailWidget, &AppDetailWidget::recreateIntegrationRequested, this, &MainWindow::onRecreateIntegration);
    connect(m_detailWidget, &AppDetailWidget::checkDependenciesRequested, this, &MainWindow::onCheckDependencies);
    connect(m_detailWidget, &AppDetailWidget::openInstallFolderRequested, this, &MainWindow::onOpenInstallFolder);
    connect(m_detailWidget, &AppDetailWidget::checkAppRequested, this, &MainWindow::onCheckApp);
    connect(m_detailWidget, &AppDetailWidget::uninstallRequested, this, &MainWindow::onUninstallApp);
    connect(m_detailWidget, &AppDetailWidget::cleanRequested, this, &MainWindow::onCleanApp);
    connect(m_detailWidget, &AppDetailWidget::cancelRequested, m_manager, &AppManager::cancelOperation);
    connect(m_detailWidget, &AppDetailWidget::openReleasesRequested, this,
            [](const QString& url) { QDesktopServices::openUrl(QUrl(url)); });

    detailScroll->setWidget(m_detailWidget);

    splitter->addWidget(m_appTree);
    splitter->addWidget(detailScroll);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    const int minWindowW = qMax(820, m_appTree->minimumWidth() + minDetailW + 28);
    setMinimumSize(minWindowW, 500);
    resize(qMax(960, minWindowW), 620);
    splitter->setSizes({310, qMax(minDetailW, width() - 330)});
    mainLayout->addWidget(splitter, 1);

    // --- Collapsible Activity Log (hidden by default; toggled from status bar) ---
    m_logView = new QPlainTextEdit(central);
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(500);
    m_logView->setFixedHeight(130);
    m_logView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_logView->setPlaceholderText(QStringLiteral("Activity log will appear here (downloads, SHA-256 verification, extraction, integration)..."));
    m_logView->setVisible(false);
    mainLayout->addWidget(m_logView);

    setCentralWidget(central);

    // Status bar toggle for Activity Log
    m_logToggleBtn = new QToolButton(statusBar());
    m_logToggleBtn->setText(QStringLiteral("Activity Log"));
    m_logToggleBtn->setIcon(QIcon::fromTheme(QStringLiteral("utilities-log-viewer")));
    m_logToggleBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_logToggleBtn->setCheckable(true);
    m_logToggleBtn->setAutoRaise(true);
    connect(m_logToggleBtn, &QToolButton::toggled, m_logView, &QWidget::setVisible);
    statusBar()->addPermanentWidget(m_logToggleBtn);

    // Populate list & select first app
    populateAppList();

    connect(m_manager, &AppManager::appStateChanged, this, &MainWindow::onAppStateChanged);
    connect(m_manager, &AppManager::iconCached, this, &MainWindow::onIconCached);
    connect(m_manager, &AppManager::allChecksFinished, this, &MainWindow::onAllChecksFinished);
    connect(m_manager, &AppManager::operationFinished, this, &MainWindow::onOperationFinished);
    connect(m_manager, &AppManager::selfUpdateCompleted, this, &MainWindow::onSelfUpdateCompleted);
    connect(m_manager, &AppManager::logMessage, this, &MainWindow::onLogMessage);

    updateSelfIntegrationBanner();
    updateToolbarState();

    statusBar()->showMessage(QStringLiteral("Checking GitHub releases..."));
    m_manager->fetchCardIcons();
    m_manager->checkAll();
}

void MainWindow::populateAppList() {
    m_appTree->clear();
    m_items.clear();

    QTreeWidgetItem* firstAppItem = nullptr;

    auto addGroup = [&](AppKind kind, const QString& heading) {
        auto* sectionItem = new QTreeWidgetItem(m_appTree);
        sectionItem->setText(0, heading);
        sectionItem->setData(0, RoleIsSection, true);
        sectionItem->setFlags(Qt::ItemIsEnabled);

        for (const auto& st : m_manager->states()) {
            if (st.spec.kind != kind) {
                continue;
            }
            auto* item = new QTreeWidgetItem(sectionItem);
            item->setData(0, RoleIsSection, false);
            item->setData(0, RoleAppId, st.spec.id);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            m_items.insert(st.spec.id, item);
            updateListItem(st.spec.id);
            if (!firstAppItem) {
                firstAppItem = item;
            }
        }
        sectionItem->setExpanded(true);
    };

    addGroup(AppKind::DesktopApp, QStringLiteral("Desktop Applications"));
    addGroup(AppKind::SteamCompatTool, QStringLiteral("Steam Compatibility Tools"));

    if (firstAppItem) {
        m_appTree->setCurrentItem(firstAppItem);
    }
}

QIcon MainWindow::resolveListIcon(const AppSpec& spec) const {
    QIcon icon;

    if (!spec.desktop.embeddedIconPath.isEmpty()) {
        icon = QIcon(spec.desktop.embeddedIconPath);
    }
    if (icon.isNull() && spec.kind == AppKind::DesktopApp && !spec.desktop.iconName.isEmpty()) {
        const QString expected = DesktopIntegration::expectedIconPath(spec, m_manager->paths());
        if (!expected.isEmpty() && QFile::exists(expected)) {
            icon = QIcon(expected);
        }
    }
    if (icon.isNull()) {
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

void MainWindow::updateListItem(const QString& appId) {
    QTreeWidgetItem* item = m_items.value(appId, nullptr);
    const AppState* st = m_manager->stateFor(appId);
    if (!item || !st) {
        return;
    }

    item->setText(0, st->spec.displayName);
    item->setIcon(0, resolveListIcon(st->spec));
    item->setData(0, RoleBusy, st->busy);
    item->setData(0, RoleProgress, st->progressPercent);

    // Secondary line + compact badge
    QString subtitle;
    QString badgeText;
    QString badgeBg;
    QString badgeFg = QStringLiteral("#ffffff");

    if (st->busy) {
        subtitle = st->operationStatus.isEmpty() ? QStringLiteral("Working...") : st->operationStatus;
        badgeText = (st->progressPercent >= 0) ? QStringLiteral("%1%").arg(st->progressPercent)
                                               : QStringLiteral("Busy");
        badgeBg = QStringLiteral("#2563eb");
    } else if (!st->installed) {
        if (st->checking) {
            subtitle = QStringLiteral("Not installed · Checking...");
        } else if (st->latestStable.has_value()) {
            subtitle = QStringLiteral("Not installed · Latest %1").arg(st->latestStable->tag);
        } else if (st->fetchError) {
            subtitle = QStringLiteral("Not installed · Check failed");
        } else {
            subtitle = QStringLiteral("Not installed");
        }
    } else {
        const QString ver = st->installedVersion.isEmpty() ? QStringLiteral("Installed") : st->installedVersion;
        const bool brokenIntegration =
            st->spec.kind == AppKind::DesktopApp && !st->integration.isComplete();
        const bool missingDeps =
            st->spec.kind == AppKind::DesktopApp && st->spec.checkSharedLibs &&
            st->depCheck.checked && st->depCheck.hasIssues();

        if (st->hasUpdate()) {
            const auto target = st->updateTarget();
            subtitle = QStringLiteral("%1 → %2").arg(ver, target->tag);
            badgeText = QStringLiteral("Update");
            badgeBg = QStringLiteral("#2563eb");
        } else if (missingDeps) {
            subtitle = QStringLiteral("%1 · Missing dependencies").arg(ver);
            badgeText = QStringLiteral("! Deps");
            badgeBg = QStringLiteral("#b45309");
        } else if (brokenIntegration) {
            subtitle = QStringLiteral("%1 · Integration missing").arg(ver);
            badgeText = QStringLiteral("! Setup");
            badgeBg = QStringLiteral("#b45309");
        } else if (st->installedIsPreRelease) {
            subtitle = st->stableIsAheadOfInstalled() && st->latestStable.has_value()
                           ? QStringLiteral("%1 · Stable %2 available").arg(ver, st->latestStable->tag)
                           : QStringLiteral("%1 · Up to date").arg(ver);
            badgeText = QStringLiteral("Pre");
            badgeBg = QStringLiteral("#7b2cbf");
        } else if (st->checking) {
            subtitle = QStringLiteral("%1 · Checking...").arg(ver);
            badgeText = QStringLiteral("Stable");
            badgeBg = QStringLiteral("#2a7b4f");
        } else {
            subtitle = QStringLiteral("%1 · Up to date").arg(ver);
            badgeText = QStringLiteral("Stable");
            badgeBg = QStringLiteral("#2a7b4f");
        }
    }

    item->setData(0, RoleSubtitle, subtitle);
    item->setData(0, RoleBadgeText, badgeText);
    item->setData(0, RoleBadgeBgHex, badgeBg);
    item->setData(0, RoleBadgeFgHex, badgeFg);
}

void MainWindow::onCurrentItemChanged(QTreeWidgetItem* current, QTreeWidgetItem* previous) {
    Q_UNUSED(previous);
    if (!current || current->data(0, RoleIsSection).toBool()) {
        return;
    }
    const QString appId = current->data(0, RoleAppId).toString();
    if (const AppState* st = m_manager->stateFor(appId)) {
        m_detailWidget->setAppState(*st);
    }
}

void MainWindow::onListContextMenu(const QPoint& pos) {
    QTreeWidgetItem* item = m_appTree->itemAt(pos);
    if (!item || item->data(0, RoleIsSection).toBool()) {
        return;
    }
    const QString appId = item->data(0, RoleAppId).toString();
    const AppState* st = m_manager->stateFor(appId);
    if (!st) {
        return;
    }
    m_appTree->setCurrentItem(item);

    QMenu menu(this);
    if (st->busy) {
        menu.addAction(QIcon::fromTheme(QStringLiteral("process-stop")),
                       QStringLiteral("Cancel Operation"),
                       this, [this, appId]() { m_manager->cancelOperation(appId); });
    } else if (!st->installed) {
        QAction* instAct = menu.addAction(
            QIcon::fromTheme(QStringLiteral("download")),
            QStringLiteral("Install Stable"),
            this, [this, appId]() { onInstallStable(appId); });
        instAct->setEnabled(st->canInstallStable());
        if (st->spec.trackPreReleases) {
            QAction* preAct = menu.addAction(
                QIcon::fromTheme(QStringLiteral("applications-development")),
                QStringLiteral("Install Pre-release"),
                this, [this, appId]() { onInstallPreRelease(appId); });
            preAct->setEnabled(st->canInstallPreRelease());
        }
    } else {
        if (st->hasUpdate()) {
            menu.addAction(QIcon::fromTheme(QStringLiteral("system-software-update")),
                           QStringLiteral("Update"),
                           this, [this, appId]() { onUpdateApp(appId); });
        }
        if (st->spec.kind == AppKind::DesktopApp) {
            menu.addAction(QIcon::fromTheme(QStringLiteral("tools-wizard")),
                           QStringLiteral("Recreate Desktop Integration"),
                           this, [this, appId]() { onRecreateIntegration(appId); });
            if (st->spec.checkSharedLibs) {
                QAction* depsAct = menu.addAction(
                    QIcon::fromTheme(QStringLiteral("dialog-information")),
                    QStringLiteral("Check Dependencies"),
                    this, [this, appId]() { onCheckDependencies(appId); });
                depsAct->setEnabled(st->canCheckDependencies());
            }
        }
        menu.addAction(QIcon::fromTheme(QStringLiteral("folder-open")),
                       QStringLiteral("Open Install Folder"),
                       this, [this, appId]() { onOpenInstallFolder(appId); });
    }

    menu.addAction(QIcon::fromTheme(QStringLiteral("view-refresh")),
                   QStringLiteral("Check for Updates"),
                   this, [this, appId]() { onCheckApp(appId); });
    menu.addAction(QIcon::fromTheme(QStringLiteral("internet-web-browser")),
                   QStringLiteral("Open GitHub Releases"),
                   this, [repo = st->spec.githubRepo]() {
                       QDesktopServices::openUrl(
                           QUrl(QStringLiteral("https://github.com/%1/releases").arg(repo)));
                   });

    if (!st->busy && (st->canUninstall() || st->canClean())) {
        menu.addSeparator();
        if (st->canUninstall()) {
            menu.addAction(QIcon::fromTheme(QStringLiteral("edit-delete")),
                           QStringLiteral("Uninstall..."),
                           this, [this, appId]() { onUninstallApp(appId); });
        }
        if (st->canClean()) {
            menu.addAction(QIcon::fromTheme(QStringLiteral("edit-clear-all")),
                           QStringLiteral("Clean (Full Wipe)..."),
                           this, [this, appId]() { onCleanApp(appId); });
        }
    }

    menu.exec(m_appTree->viewport()->mapToGlobal(pos));
}

void MainWindow::updateSelfIntegrationBanner() {
    if (m_selfBannerDismissed || m_manager->paths().isSandboxed) {
        m_selfBanner->setVisible(false);
        return;
    }
    QString reason;
    if (m_manager->needsSelfIntegration(&reason)) {
        m_selfBannerLabel->setText(
            reason + QStringLiteral(" Install it into your apps folder and create its desktop entry & icon?"));
        m_selfBanner->setVisible(true);
    } else {
        m_selfBanner->setVisible(false);
    }
}

bool MainWindow::hasActiveOperations() const {
    for (const auto& st : m_manager->states()) {
        if (st.busy) {
            return true;
        }
    }
    return false;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (hasActiveOperations()) {
        const auto ans = QMessageBox::question(
            this,
            QStringLiteral("Operation in Progress"),
            QStringLiteral("A download or installation is currently running.\n\n"
                           "Cancel it and close Frog Tarball?"));
        if (ans != QMessageBox::Yes) {
            event->ignore();
            return;
        }
    }
    event->accept();
}

void MainWindow::onAppStateChanged(const QString& appId) {
    updateListItem(appId);
    if (m_detailWidget->currentAppId() == appId) {
        if (const AppState* st = m_manager->stateFor(appId)) {
            m_detailWidget->setAppState(*st);
        }
    }
    updateToolbarState();
    updateSelfIntegrationBanner();
}

void MainWindow::onIconCached(const QString& appId) {
    updateListItem(appId);
    if (m_detailWidget->currentAppId() == appId) {
        m_detailWidget->refreshIcon();
    }
}

void MainWindow::onAllChecksFinished() {
    updateToolbarState();
    int updates = 0;
    for (const auto& st : m_manager->states()) {
        if (st.hasUpdate()) {
            ++updates;
        }
    }
    const QString timeStr = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    if (updates > 0) {
        statusBar()->showMessage(
            QStringLiteral("Checked at %1 — %2 update(s) available.").arg(timeStr).arg(updates));
    } else {
        statusBar()->showMessage(
            QStringLiteral("Checked at %1 — All installed software is up to date.").arg(timeStr));
    }
}

void MainWindow::onOperationFinished(const QString& appId, bool success, const QString& message) {
    Q_UNUSED(appId);
    statusBar()->showMessage(message, 8000);
    if (!success && !message.contains(QStringLiteral("cancelled"), Qt::CaseInsensitive)) {
        QMessageBox::warning(this, QStringLiteral("Operation Failed"), message);
    }
}

void MainWindow::onSelfUpdateCompleted(const QString& newBinaryPath, const QString& newVersion) {
    if (m_manager->paths().isSandboxed) {
        return;
    }
    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("Frog Tarball Updated"),
        QStringLiteral("Frog Tarball %1 has been installed to:\n%2\n\nRestart Frog Tarball now to use the new version?")
            .arg(newVersion, newBinaryPath));
    if (ans == QMessageBox::Yes) {
        if (QProcess::startDetached(newBinaryPath, {})) {
            QApplication::quit();
        }
    }
}

void MainWindow::onLogMessage(const QString& appId, const QString& message) {
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_logView->appendPlainText(QStringLiteral("[%1] [%2] %3").arg(ts, appId, message));
}

void MainWindow::onInstallStable(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->latestStable.has_value()) return;
    m_manager->installOrSwitch(appId, TargetChannel::Stable);
}

void MainWindow::onInstallPreRelease(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->latestPreRelease.has_value()) return;

    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("Install Pre-release"),
        QStringLiteral("Install pre-release %1 of %2?\n\nPre-releases may be unstable.")
            .arg(st->latestPreRelease->tag, st->spec.displayName));
    if (ans == QMessageBox::Yes) {
        m_manager->installOrSwitch(appId, TargetChannel::PreRelease);
    }
}

void MainWindow::onUpdateApp(const QString& appId) {
    m_manager->updateApp(appId);
}

void MainWindow::onMoveToPreRelease(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->latestPreRelease.has_value()) return;

    QString msg = QStringLiteral("Switch %1 from %2 (stable) to pre-release %3?")
                      .arg(st->spec.displayName, st->installedVersion, st->latestPreRelease->tag);
    if (!st->preReleaseIsAheadOfStable()) {
        msg += QStringLiteral("\n\nNote: This pre-release is older than the latest stable release.");
    }
    const auto ans = QMessageBox::question(this, QStringLiteral("Switch to Pre-release"), msg);
    if (ans == QMessageBox::Yes) {
        m_manager->installOrSwitch(appId, TargetChannel::PreRelease);
    }
}

void MainWindow::onMoveToStable(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->latestStable.has_value()) return;

    QString msg = QStringLiteral("Switch %1 from %2 (pre-release) to stable %3?")
                      .arg(st->spec.displayName, st->installedVersion, st->latestStable->tag);
    if (!st->stableIsAheadOfInstalled()) {
        msg += QStringLiteral(
            "\n\nNote: This will downgrade from a newer pre-release back to the latest stable version.");
    }
    const auto ans = QMessageBox::question(this, QStringLiteral("Switch to Stable"), msg);
    if (ans == QMessageBox::Yes) {
        m_manager->installOrSwitch(appId, TargetChannel::Stable);
    }
}

void MainWindow::onRecreateIntegration(const QString& appId) {
    m_manager->recreateIntegration(appId);
}

void MainWindow::onRecreateAllIntegrations() {
    int count = 0;
    for (const auto& st : m_manager->states()) {
        if (st.canRecreateIntegration()) {
            ++count;
        }
    }
    if (count == 0) {
        statusBar()->showMessage(QStringLiteral("No installed desktop applications to integrate."), 5000);
        return;
    }
    m_manager->recreateAllIntegrations();
}

void MainWindow::onOpenInstallFolder(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->installed || st->installPath.isEmpty()) {
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(st->installPath));
}

void MainWindow::onCheckApp(const QString& appId) {
    statusBar()->showMessage(QStringLiteral("Checking GitHub releases..."));
    m_manager->checkApp(appId);
}

void MainWindow::onCheckDependencies(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->canCheckDependencies()) {
        return;
    }
    statusBar()->showMessage(
        QStringLiteral("Checking shared library dependencies for %1...").arg(st->spec.displayName),
        4000);
    m_manager->checkDependencies(appId, true);
}

void MainWindow::onUninstallApp(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->installed) return;

    QString prompt;
    if (st->spec.kind == AppKind::SteamCompatTool) {
        prompt = QStringLiteral(
                     "Remove %1 from:\n%2\n\n"
                     "Other folders in compatibilitytools.d will not be touched. "
                     "Restart Steam afterward to refresh its compatibility tool list.")
                     .arg(st->spec.displayName, st->installPath);
    } else {
        prompt = QStringLiteral(
                     "Remove %1 from %2 along with its .desktop entry and icon?\n\n"
                     "Your application settings and user data in ~/.config will not be deleted.")
                     .arg(st->spec.displayName, st->installPath);
    }

    const auto ans = QMessageBox::question(
        this,
        QStringLiteral("Uninstall %1").arg(st->spec.displayName),
        prompt);
    if (ans == QMessageBox::Yes) {
        m_manager->uninstallApp(appId);
    }
}

void MainWindow::onCleanApp(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st) return;

    const QStringList targets = m_manager->collectCleanTargets(appId);
    if (targets.isEmpty()) {
        QMessageBox::information(
            this,
            QStringLiteral("Clean %1").arg(st->spec.displayName),
            QStringLiteral("No files or configuration directories were found for %1.")
                .arg(st->spec.displayName));
        return;
    }

    QStringList bulletList;
    for (const QString& p : targets) {
        bulletList << (QStringLiteral("  • ") + p);
    }

    QString note;
    if (st->spec.id == QStringLiteral("heroic")) {
        note = QStringLiteral("\n\nNote: Downloaded game libraries (e.g. ~/Games/Heroic) are NOT deleted.");
    } else if (st->spec.kind == AppKind::SteamCompatTool) {
        note = QStringLiteral("\n\nNote: Other folders in compatibilitytools.d are NOT deleted.");
    }

    const auto ans = QMessageBox::warning(
        this,
        QStringLiteral("Clean %1 (Full Wipe)").arg(st->spec.displayName),
        QStringLiteral("Permanently delete ALL of the following files and folders for %1?\n\n%2%3")
            .arg(st->spec.displayName, bulletList.join(QLatin1Char('\n')), note),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);

    if (ans == QMessageBox::Yes) {
        m_manager->cleanApp(appId);
    }
}

void MainWindow::onUpdateAll() {
    for (const auto& st : m_manager->states()) {
        if (st.hasUpdate() && !st.busy) {
            m_manager->updateApp(st.spec.id);
        }
    }
}

void MainWindow::onOpenSettings() {
    if (hasActiveOperations()) {
        QMessageBox::information(
            this,
            QStringLiteral("Operation in Progress"),
            QStringLiteral("Please wait for active downloads or installations to finish before changing directories."));
        return;
    }

    SettingsDialog dlg(m_manager->paths().appsDir, m_manager->paths().compatToolsDir, this);
    if (dlg.exec() == QDialog::Accepted) {
        Paths::saveUserSettings(dlg.appsDir(), dlg.compatToolsDir());
        m_manager->setPaths(Paths::fromUserSettings());
        updateSelfIntegrationBanner();
        statusBar()->showMessage(QStringLiteral("Settings saved."), 5000);
    }
}

void MainWindow::onInstallSelfNow() {
    QString installedBin;
    QString err;
    if (!m_manager->installSelfFromRunningBinary(&installedBin, &err)) {
        QMessageBox::warning(this, QStringLiteral("Self-Installation Failed"), err);
        return;
    }

    updateSelfIntegrationBanner();
    statusBar()->showMessage(QStringLiteral("Frog Tarball installed and integrated."), 8000);

    const QString runningBin = QCoreApplication::applicationFilePath();
    if (QFileInfo(runningBin).canonicalFilePath() != QFileInfo(installedBin).canonicalFilePath()) {
        const auto ans = QMessageBox::question(
            this,
            QStringLiteral("Frog Tarball Installed"),
            QStringLiteral("Frog Tarball was installed to:\n%1\n\nDesktop entry and icon were created.\n\nRelaunch from the installed location now?")
                .arg(installedBin));
        if (ans == QMessageBox::Yes && QProcess::startDetached(installedBin, {})) {
            QApplication::quit();
        }
    }
}

void MainWindow::updateToolbarState() {
    bool anyChecking = false;
    int updatableCount = 0;
    int integrableCount = 0;
    for (const auto& st : m_manager->states()) {
        if (st.checking) anyChecking = true;
        if (st.hasUpdate() && !st.busy) ++updatableCount;
        if (st.canRecreateIntegration()) ++integrableCount;
    }
    m_refreshAction->setEnabled(!anyChecking);
    m_updateAllAction->setEnabled(updatableCount > 0);
    m_updateAllAction->setText(updatableCount > 0
                                   ? QStringLiteral("Update All (%1)").arg(updatableCount)
                                   : QStringLiteral("Update All"));
    m_recreateAllAct->setEnabled(integrableCount > 0);
}

} // namespace tu
