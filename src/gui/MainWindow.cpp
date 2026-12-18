#include "gui/MainWindow.h"

#include "core/DesktopIntegration.h"
#include "core/Paths.h"
#include "gui/SettingsDialog.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QStatusBar>
#include <QStyle>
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

    // --- Modern Plasma Toolbar: [Refresh] [Update All] [Cancel All]  <spacer>  [Tools ▾] [Settings] ---
    auto* toolbar = addToolBar(QStringLiteral("Main"));
    toolbar->setObjectName(QStringLiteral("MainToolBar"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    m_refreshAction = toolbar->addAction(
        GuiTheme::themedIcon(QStringLiteral("view-refresh")),
        QStringLiteral("&Refresh"),
        this, [this]() {
            statusBar()->showMessage(QStringLiteral("Checking GitHub releases..."));
            m_manager->fetchCardIcons();
            m_manager->checkAll();
        });
    m_refreshAction->setShortcut(QKeySequence::Refresh);
    m_refreshAction->setToolTip(QStringLiteral("Refresh local state and check GitHub releases (F5)"));

    m_updateAllAction = toolbar->addAction(
        GuiTheme::themedIcon(QStringLiteral("system-software-update")),
        QStringLiteral("Update All"),
        this, &MainWindow::onUpdateAll);
    m_updateAllAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+U")));
    m_updateAllAction->setEnabled(false);

    m_cancelAllAction = toolbar->addAction(
        GuiTheme::themedIcon(QStringLiteral("process-stop")),
        QStringLiteral("Cancel All"),
        this, &MainWindow::onCancelAll);
    m_cancelAllAction->setToolTip(QStringLiteral("Cancel all running downloads and installations"));
    m_cancelAllAction->setVisible(false);

    auto* toolbarSpacer = new QWidget(toolbar);
    toolbarSpacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    toolbar->addWidget(toolbarSpacer);

    auto* toolsBtn = new QToolButton(toolbar);
    toolsBtn->setText(QStringLiteral("&Tools"));
    toolsBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("applications-utilities"),
                                           QStringLiteral("preferences-system")));
    toolsBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolsBtn->setPopupMode(QToolButton::InstantPopup);
    toolsBtn->setAutoRaise(true);
    toolsBtn->setFocusPolicy(Qt::TabFocus);

    auto* toolsMenu = new QMenu(toolsBtn);
    m_recreateAllAct = toolsMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("tools-wizard"), QStringLiteral("preferences-desktop")),
        QStringLiteral("Repair All App Launchers"),
        this, &MainWindow::onRecreateAllIntegrations);
    toolsMenu->addSeparator();
    toolsMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("folder-open")),
        QStringLiteral("Open Apps Folder"),
        this, [this]() {
            QDir().mkpath(m_manager->paths().appsDir);
            openUrlSafe(QUrl::fromLocalFile(m_manager->paths().appsDir), QStringLiteral("Apps folder"));
        });
    toolsMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("applications-games")),
        QStringLiteral("Open Steam Proton Folder"),
        this, [this]() {
            QDir().mkpath(m_manager->paths().compatToolsDir);
            openUrlSafe(QUrl::fromLocalFile(m_manager->paths().compatToolsDir),
                        QStringLiteral("Steam Proton folder"));
        });
    toolsMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("application-x-desktop"), QStringLiteral("folder-open")),
        QStringLiteral("Open App Launchers Folder"),
        this, [this]() {
            QDir().mkpath(m_manager->paths().desktopDir);
            openUrlSafe(QUrl::fromLocalFile(m_manager->paths().desktopDir),
                        QStringLiteral("App Launchers folder"));
        });
    toolsMenu->addSeparator();
    toolsMenu->addAction(
        GuiTheme::themedIcon(QStringLiteral("help-about"), QStringLiteral("dialog-information")),
        QStringLiteral("About Frog Tarball"),
        this, &MainWindow::onShowAbout);
    toolsBtn->setMenu(toolsMenu);
    toolbar->addWidget(toolsBtn);

    m_settingsAction = toolbar->addAction(
        GuiTheme::themedIcon(QStringLiteral("configure"), QStringLiteral("preferences-system")),
        QStringLiteral("&Settings"),
        this, &MainWindow::onOpenSettings);
    m_settingsAction->setShortcut(QKeySequence::Preferences);
    m_settingsAction->setToolTip(
        m_manager->paths().isSandboxed
            ? QStringLiteral("Inspect sandbox paths (read-only while running in sandbox mode)")
            : QStringLiteral("Configure install folders (Ctrl+,)"));

    // Make generated toolbar buttons keyboard-reachable via Tab (no QMenuBar needed)
    for (QAction* act : {m_refreshAction, m_updateAllAction, m_cancelAllAction, m_settingsAction}) {
        if (QWidget* w = toolbar->widgetForAction(act)) {
            w->setFocusPolicy(Qt::TabFocus);
        }
    }

    // Standard KDE global shortcuts (Quit routes through close() so closeEvent runs!)
    auto* quitShortcut = new QShortcut(QKeySequence::Quit, this);
    connect(quitShortcut, &QShortcut::activated, this, &QWidget::close);

    auto* logShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+L")), this);
    connect(logShortcut, &QShortcut::activated, this, [this]() {
        setActivityLogVisible(!m_logContainer->isVisible());
    });

    // --- Central Layout (edge-to-edge Breeze master-detail framing) ---
    auto* central = new QWidget(this);
    auto* mainLayout = new QVBoxLayout(central);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // Top banners container (hidden completely when no banners are active)
    m_bannerBox = new QWidget(central);
    auto* bannerLayout = new QVBoxLayout(m_bannerBox);
    bannerLayout->setContentsMargins(8, 6, 8, 4);
    bannerLayout->setSpacing(6);

    if (m_manager->paths().isSandboxed) {
        m_sandboxBanner = new InlineBanner(BannerSeverity::Warning, m_bannerBox);
        m_sandboxBanner->setText(
            QStringLiteral("Sandbox mode — everything stays inside %1 (your real apps and Steam folders won't be touched).")
                .arg(m_manager->paths().sandboxRoot));
        bannerLayout->addWidget(m_sandboxBanner);
    }

    // First-run / self-integration banner
    m_selfBanner = new InlineBanner(BannerSeverity::Info, m_bannerBox);
    m_selfRelaunchBtn = m_selfBanner->addActionButton(QStringLiteral("Relaunch Installed Copy"));
    connect(m_selfRelaunchBtn, &QPushButton::clicked, this, &MainWindow::onRelaunchInstalledSelf);
    m_selfInstallBtn = m_selfBanner->addActionButton(QStringLiteral("Install to Apps Folder"));
    connect(m_selfInstallBtn, &QPushButton::clicked, this, &MainWindow::onInstallSelfNow);
    auto* dismissSelfBtn = m_selfBanner->addActionButton(QStringLiteral("Not Now"));
    connect(dismissSelfBtn, &QPushButton::clicked, this, [this]() {
        m_selfBannerDismissed = true;
        m_selfBanner->setVisible(false);
        updateLauncherNoticeBanner();
        updateBannerBoxVisibility();
    });
    m_selfBanner->setVisible(false);
    bannerLayout->addWidget(m_selfBanner);

    // Non-blocking deferred self-update restart banner
    m_selfRestartBanner = new InlineBanner(BannerSeverity::Info, m_bannerBox);
    m_selfRestartBtn = m_selfRestartBanner->addActionButton(
        QStringLiteral("Restart Now"),
        GuiTheme::themedIcon(QStringLiteral("system-reboot"), QStringLiteral("view-refresh")));
    connect(m_selfRestartBtn, &QPushButton::clicked, this, &MainWindow::onRestartForSelfUpdate);
    auto* laterBtn = m_selfRestartBanner->addActionButton(QStringLiteral("Later"));
    connect(laterBtn, &QPushButton::clicked, this, [this]() {
        m_selfRestartBanner->setVisible(false);
        updateBannerBoxVisibility();
    });
    m_selfRestartBanner->setVisible(false);
    bannerLayout->addWidget(m_selfRestartBanner);

    // Non-blocking banner for missing, broken, or outdated app launchers / icons
    m_launcherNoticeBanner = new InlineBanner(BannerSeverity::Info, m_bannerBox);
    m_launcherNoticeBtn = m_launcherNoticeBanner->addActionButton(
        QStringLiteral("Update Launchers"),
        GuiTheme::themedIcon(QStringLiteral("tools-wizard"), QStringLiteral("preferences-desktop")));
    connect(m_launcherNoticeBtn, &QPushButton::clicked, this, &MainWindow::onRepairOutdatedLaunchers);
    auto* dismissLauncherBtn = m_launcherNoticeBanner->addActionButton(QStringLiteral("Not Now"));
    connect(dismissLauncherBtn, &QPushButton::clicked, this, [this]() {
        m_launcherBannerDismissed = true;
        m_launcherNoticeBanner->setVisible(false);
        updateBannerBoxVisibility();
    });
    m_launcherNoticeBanner->setVisible(false);
    bannerLayout->addWidget(m_launcherNoticeBanner);

    m_bannerBox->setVisible(m_sandboxBanner != nullptr);
    mainLayout->addWidget(m_bannerBox);

    // --- Vertical Splitter: Master-Detail (top) + Resizable Activity Log (bottom) ---
    m_verticalSplitter = new QSplitter(Qt::Vertical, central);
    m_verticalSplitter->setChildrenCollapsible(false);

    m_horizontalSplitter = new QSplitter(Qt::Horizontal, m_verticalSplitter);
    m_horizontalSplitter->setChildrenCollapsible(false);

    // Left Pane: Compact Categorized List (section-skipping AppListTree)
    m_appTree = new AppListTree(m_horizontalSplitter);
    m_appTree->setAccessibleName(QStringLiteral("Managed Software"));
    m_appTree->setHeaderHidden(true);
    m_appTree->setRootIsDecorated(false);
    m_appTree->setItemsExpandable(false);
    m_appTree->setExpandsOnDoubleClick(false);
    m_appTree->setIndentation(0);
    m_appTree->setUniformRowHeights(false);
    m_appTree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_appTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_appTree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_appTree->setFrameShape(QFrame::NoFrame);
    m_delegate = new AppListDelegate(m_appTree);
    m_appTree->setItemDelegate(m_delegate);
    m_appTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_appTree->setMinimumWidth(240);

    connect(m_appTree, &QTreeWidget::currentItemChanged, this, &MainWindow::onCurrentItemChanged);
    connect(m_appTree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item, int) {
        if (item && !item->data(0, RoleIsSection).toBool()) {
            m_detailWidget->focusPrimaryAction();
        }
    });
    connect(m_appTree, &QWidget::customContextMenuRequested, this, &MainWindow::onListContextMenu);

    // Right Pane: Frameless Scrollable Inspector
    auto* detailScroll = new QScrollArea(m_horizontalSplitter);
    detailScroll->setWidgetResizable(true);
    detailScroll->setFrameShape(QFrame::NoFrame);
    detailScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_detailWidget = new AppDetailWidget(m_manager, detailScroll);
    const int minDetailW = m_detailWidget->recommendedMinimumWidth();
    detailScroll->setMinimumWidth(minDetailW);

    connect(m_detailWidget, &AppDetailWidget::installSelfRequested, this, &MainWindow::onInstallSelfNow);
    connect(m_detailWidget, &AppDetailWidget::installStableRequested, this, &MainWindow::onInstallStable);
    connect(m_detailWidget, &AppDetailWidget::installPreReleaseRequested, this, &MainWindow::onInstallPreRelease);
    connect(m_detailWidget, &AppDetailWidget::updateRequested, this, &MainWindow::onUpdateApp);
    connect(m_detailWidget, &AppDetailWidget::launchRequested, this, &MainWindow::onLaunchApp);
    connect(m_detailWidget, &AppDetailWidget::moveToPreReleaseRequested, this, &MainWindow::onMoveToPreRelease);
    connect(m_detailWidget, &AppDetailWidget::moveToStableRequested, this, &MainWindow::onMoveToStable);
    connect(m_detailWidget, &AppDetailWidget::recreateIntegrationRequested, this, &MainWindow::onRecreateIntegration);
    connect(m_detailWidget, &AppDetailWidget::repairCompatVdfRequested, this, &MainWindow::onRepairCompatVdf);
    connect(m_detailWidget, &AppDetailWidget::checkDependenciesRequested, this, &MainWindow::onCheckDependencies);
    connect(m_detailWidget, &AppDetailWidget::openInstallFolderRequested, this, &MainWindow::onOpenInstallFolder);
    connect(m_detailWidget, &AppDetailWidget::checkAppRequested, this, &MainWindow::onCheckApp);
    connect(m_detailWidget, &AppDetailWidget::uninstallRequested, this, &MainWindow::onUninstallApp);
    connect(m_detailWidget, &AppDetailWidget::cleanRequested, this, &MainWindow::onCleanApp);
    connect(m_detailWidget, &AppDetailWidget::cancelRequested, m_manager, &AppManager::cancelOperation);
    connect(m_detailWidget, &AppDetailWidget::dismissErrorRequested, m_manager, &AppManager::clearLastError);
    connect(m_detailWidget, &AppDetailWidget::openActivityLogRequested, this, [this]() {
        setActivityLogVisible(true);
    });
    connect(m_detailWidget, &AppDetailWidget::openReleasesRequested, this, [this](const QString& url) {
        openUrlSafe(QUrl(url), QStringLiteral("GitHub link"));
    });

    detailScroll->setWidget(m_detailWidget);

    m_horizontalSplitter->addWidget(m_appTree);
    m_horizontalSplitter->addWidget(detailScroll);
    m_horizontalSplitter->setStretchFactor(0, 0);
    m_horizontalSplitter->setStretchFactor(1, 1);

    // --- Collapsible Resizable Activity Log Drawer ---
    m_logContainer = new QWidget(m_verticalSplitter);
    m_logContainer->setMinimumHeight(100);
    auto* logVBox = new QVBoxLayout(m_logContainer);
    logVBox->setContentsMargins(8, 4, 8, 6);
    logVBox->setSpacing(4);

    auto* logHeader = new QHBoxLayout();
    logHeader->setContentsMargins(0, 0, 0, 0);
    logHeader->setSpacing(6);
    auto* logTitle = new QLabel(QStringLiteral("Activity Log"), m_logContainer);
    QFont lf = logTitle->font();
    lf.setBold(true);
    logTitle->setFont(lf);
    logHeader->addWidget(logTitle);
    logHeader->addStretch();

    auto* copyLogBtn = new QToolButton(m_logContainer);
    copyLogBtn->setText(QStringLiteral("Copy All"));
    copyLogBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("edit-copy")));
    copyLogBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    copyLogBtn->setAutoRaise(true);
    connect(copyLogBtn, &QToolButton::clicked, this, [this]() {
        if (QClipboard* cb = QApplication::clipboard()) {
            cb->setText(m_logView->toPlainText());
            statusBar()->showMessage(QStringLiteral("Copied activity log to clipboard."), 3000);
        }
    });
    logHeader->addWidget(copyLogBtn);

    auto* clearLogBtn = new QToolButton(m_logContainer);
    clearLogBtn->setText(QStringLiteral("Clear"));
    clearLogBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("edit-clear-all"), QStringLiteral("edit-clear")));
    clearLogBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    clearLogBtn->setAutoRaise(true);
    connect(clearLogBtn, &QToolButton::clicked, this, [this]() {
        m_logView->clear();
        m_unreadLogWarnings = 0;
        updateLogToggleLabel();
    });
    logHeader->addWidget(clearLogBtn);

    auto* closeLogBtn = new QToolButton(m_logContainer);
    closeLogBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("window-close")));
    closeLogBtn->setToolTip(QStringLiteral("Hide Activity Log (Ctrl+L)"));
    closeLogBtn->setAccessibleName(QStringLiteral("Hide Activity Log"));
    closeLogBtn->setAutoRaise(true);
    connect(closeLogBtn, &QToolButton::clicked, this, [this]() {
        setActivityLogVisible(false);
    });
    logHeader->addWidget(closeLogBtn);
    logVBox->addLayout(logHeader);

    m_logView = new QPlainTextEdit(m_logContainer);
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(1000);
    m_logView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_logView->setPlaceholderText(
        QStringLiteral("Downloads, checksum checks, and installs will show up here."));
    m_logView->setAccessibleName(QStringLiteral("Activity Log output"));
    logVBox->addWidget(m_logView, 1);

    m_verticalSplitter->addWidget(m_horizontalSplitter);
    m_verticalSplitter->addWidget(m_logContainer);
    m_verticalSplitter->setStretchFactor(0, 1);
    m_verticalSplitter->setStretchFactor(1, 0);
    m_logContainer->setVisible(false);

    mainLayout->addWidget(m_verticalSplitter, 1);
    setCentralWidget(central);

    // Compact minimum window width (~720px) for half-screen scaled Wayland tiling
    const int minWindowW = qMax(720, m_appTree->minimumWidth() + minDetailW + 16);
    setMinimumSize(minWindowW, 480);
    resize(qMax(920, minWindowW), 620);
    m_horizontalSplitter->setSizes({290, qMax(minDetailW, width() - 290)});

    // Status bar: subtle check-busy indicator + Activity Log toggle
    m_statusBusyBar = new QProgressBar(statusBar());
    m_statusBusyBar->setRange(0, 0);
    m_statusBusyBar->setFixedSize(88, 12);
    m_statusBusyBar->setTextVisible(false);
    m_statusBusyBar->setVisible(false);
    m_statusBusyBar->setAccessibleName(QStringLiteral("Checking releases"));
    statusBar()->addPermanentWidget(m_statusBusyBar);

    m_logToggleBtn = new QToolButton(statusBar());
    m_logToggleBtn->setText(QStringLiteral("Activity Log"));
    m_logToggleBtn->setIcon(GuiTheme::themedIcon(QStringLiteral("utilities-log-viewer"),
                                                 QStringLiteral("text-x-generic")));
    m_logToggleBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_logToggleBtn->setCheckable(true);
    m_logToggleBtn->setAutoRaise(true);
    m_logToggleBtn->setToolTip(QStringLiteral("Toggle Activity Log (Ctrl+L)"));
    m_logToggleBtn->setAccessibleName(QStringLiteral("Toggle Activity Log"));
    connect(m_logToggleBtn, &QToolButton::toggled, this, &MainWindow::setActivityLogVisible);
    statusBar()->addPermanentWidget(m_logToggleBtn);

    // Reduced-motion-respecting animation timer for indeterminate sidebar busy progress
    m_busyAnimTimer = new QTimer(this);
    m_busyAnimTimer->setInterval(60);
    connect(m_busyAnimTimer, &QTimer::timeout, this, [this]() {
        m_busyAnimPhase += 0.03;
        if (m_busyAnimPhase >= 1.0) {
            m_busyAnimPhase -= 1.0;
        }
        m_delegate->setBusyAnimationPhase(m_busyAnimPhase);
        for (auto it = m_items.constBegin(); it != m_items.constEnd(); ++it) {
            if (it.value()->data(0, RoleBusy).toBool() &&
                it.value()->data(0, RoleProgress).toInt() < 0) {
                m_appTree->viewport()->update(m_appTree->visualItemRect(it.value()));
            }
        }
    });

    loadUiSettings();
    populateAppList();

    connect(m_manager, &AppManager::appStateChanged, this, &MainWindow::onAppStateChanged);
    connect(m_manager, &AppManager::operationProgressChanged,
            this, &MainWindow::onOperationProgressChanged);
    connect(m_manager, &AppManager::iconCached, this, &MainWindow::onIconCached);
    connect(m_manager, &AppManager::allChecksFinished, this, &MainWindow::onAllChecksFinished);
    connect(m_manager, &AppManager::operationFinished, this, &MainWindow::onOperationFinished);
    connect(m_manager, &AppManager::manualDepCheckFinished,
            this, &MainWindow::onManualDepCheckFinished);
    connect(m_manager, &AppManager::selfUpdateCompleted, this, &MainWindow::onSelfUpdateCompleted);
    connect(m_manager, &AppManager::logMessage, this, &MainWindow::onLogMessage);

    connect(qApp, &QCoreApplication::aboutToQuit, this, &MainWindow::saveUiSettings);

    updateSelfIntegrationBanner();
    updateLauncherNoticeBanner();
    updateToolbarState();

    statusBar()->showMessage(QStringLiteral("Checking GitHub releases..."));
    m_manager->fetchCardIcons();
    m_manager->checkAll();
}

void MainWindow::loadUiSettings() {
    if (m_manager->paths().isSandboxed) {
        return;
    }
    const QSettings settings(Paths::settingsFilePath(), QSettings::IniFormat);
    const QSize savedSize = settings.value(QStringLiteral("ui/windowSize")).toSize();
    if (savedSize.isValid() && savedSize.width() >= minimumWidth() && savedSize.height() >= minimumHeight()) {
        resize(savedSize);
    }
    const QByteArray hState = settings.value(QStringLiteral("ui/horizontalSplitter")).toByteArray();
    if (!hState.isEmpty()) {
        m_horizontalSplitter->restoreState(hState);
    }
    const int savedLogH = settings.value(QStringLiteral("ui/lastOpenLogHeight"), 150).toInt();
    m_lastOpenLogHeight = qBound(100, savedLogH, 420);
    const bool showLog = settings.value(QStringLiteral("ui/showActivityLog"), false).toBool();
    if (showLog) {
        setActivityLogVisible(true);
    }
    const bool techOpen = settings.value(QStringLiteral("ui/techDetailsExpanded"), false).toBool();
    m_detailWidget->setTechnicalDetailsExpanded(techOpen);
}

void MainWindow::saveUiSettings() {
    if (m_manager->paths().isSandboxed) {
        return;
    }
    QSettings settings(Paths::settingsFilePath(), QSettings::IniFormat);
    settings.setValue(QStringLiteral("ui/windowSize"), size());
    settings.setValue(QStringLiteral("ui/horizontalSplitter"), m_horizontalSplitter->saveState());
    settings.setValue(QStringLiteral("ui/showActivityLog"), m_logContainer->isVisible());
    if (m_logContainer->isVisible() && m_logContainer->height() >= 100) {
        m_lastOpenLogHeight = m_logContainer->height();
    }
    settings.setValue(QStringLiteral("ui/lastOpenLogHeight"), m_lastOpenLogHeight);
    settings.setValue(QStringLiteral("ui/techDetailsExpanded"), m_detailWidget->isTechnicalDetailsExpanded());
    settings.sync();
}

void MainWindow::setActivityLogVisible(bool visible) {
    if (m_logContainer->isVisible() == visible) {
        return;
    }
    if (!visible && m_logContainer->height() >= 100) {
        m_lastOpenLogHeight = m_logContainer->height();
    }
    m_logContainer->setVisible(visible);
    if (m_logToggleBtn->isChecked() != visible) {
        const bool blocked = m_logToggleBtn->blockSignals(true);
        m_logToggleBtn->setChecked(visible);
        m_logToggleBtn->blockSignals(blocked);
    }
    if (visible) {
        m_unreadLogWarnings = 0;
        const int totalH = qMax(300, m_verticalSplitter->height());
        const int logH = qBound(100, m_lastOpenLogHeight, totalH / 2);
        m_verticalSplitter->setSizes({totalH - logH, logH});
    }
    updateLogToggleLabel();
}

void MainWindow::updateLogToggleLabel() {
    if (m_unreadLogWarnings > 0 && !m_logContainer->isVisible()) {
        m_logToggleBtn->setText(QStringLiteral("Activity Log (%1)").arg(m_unreadLogWarnings));
    } else {
        m_logToggleBtn->setText(QStringLiteral("Activity Log"));
    }
}

void MainWindow::openUrlSafe(const QUrl& url, const QString& description) {
    if (!QDesktopServices::openUrl(url)) {
        const QString msg = QStringLiteral("Couldn't open %1 (%2). Make sure xdg-open or a default handler is installed.")
                                .arg(description, url.toString());
        statusBar()->showMessage(msg, 8000);
        onLogMessage(QStringLiteral("system"), QStringLiteral("Warning: %1").arg(msg));
    }
}

void MainWindow::populateAppList() {
    m_appTree->clear();
    m_items.clear();

    QTreeWidgetItem* firstAppItem = nullptr;
    bool firstSection = true;

    auto addGroup = [&](AppKind kind, const QString& heading) {
        auto* sectionItem = new QTreeWidgetItem(m_appTree);
        sectionItem->setText(0, heading);
        sectionItem->setData(0, RoleIsSection, true);
        sectionItem->setData(0, RoleIsFirstSection, firstSection);
        firstSection = false;
        // Keep Qt::ItemIsEnabled (without Qt::ItemIsSelectable) for intact AT-SPI tree semantics;
        // AppListTree::moveCursor skips section headers seamlessly.
        sectionItem->setFlags(Qt::ItemIsEnabled);

        for (const auto& st : m_manager->states()) {
            if (st.spec.kind != kind) {
                continue;
            }
            auto* item = new QTreeWidgetItem(sectionItem);
            item->setData(0, RoleIsSection, false);
            item->setData(0, RoleAppId, st.spec.id);
            item->setData(0, RoleIsCompatTool, st.spec.kind == AppKind::SteamCompatTool);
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

void MainWindow::updateListItem(const QString& appId) {
    QTreeWidgetItem* item = m_items.value(appId, nullptr);
    const AppState* st = m_manager->stateFor(appId);
    if (!item || !st) {
        return;
    }

    item->setText(0, st->spec.displayName);
    item->setIcon(0, GuiTheme::resolveAppIcon(st->spec, m_manager));
    item->setData(0, RoleBusy, st->busy);
    item->setData(0, RoleProgress, st->progressPercent);

    QString subtitle;
    QString badgeText;
    BadgeTone badgeTone = BadgeTone::Neutral;
    bool isErrorSub = false;

    if (st->busy) {
        subtitle = st->operationStatus.isEmpty() ? QStringLiteral("Working...") : st->operationStatus;
        badgeText = (st->progressPercent >= 0) ? QStringLiteral("%1%").arg(st->progressPercent)
                                               : QStringLiteral("Busy");
        badgeTone = BadgeTone::Info;
    } else if (!st->installed) {
        if (st->checking) {
            subtitle = QStringLiteral("Not installed · Checking...");
        } else if (st->fetchError) {
            subtitle = QStringLiteral("Not installed · Check failed");
            badgeText = QStringLiteral("! Error");
            badgeTone = BadgeTone::Error;
            isErrorSub = true;
        } else if (st->latestStable.has_value()) {
            subtitle = QStringLiteral("Not installed · Latest %1").arg(st->latestStable->tag);
        } else {
            subtitle = QStringLiteral("Not installed");
        }
    } else {
        const QString ver = st->installedVersion.isEmpty() ? QStringLiteral("Installed") : st->installedVersion;
        const bool brokenLauncher =
            st->spec.kind == AppKind::DesktopApp && !st->integration.isComplete();
        const bool outdatedLauncher =
            st->spec.kind == AppKind::DesktopApp && st->integration.isOutdated();
        const bool brokenVdf =
            st->spec.kind == AppKind::SteamCompatTool && !st->compatVdfValid;
        const bool missingDeps =
            st->spec.kind == AppKind::DesktopApp && st->spec.checkSharedLibs &&
            st->depCheck.checked && st->depCheck.hasIssues();

        if (st->fetchError) {
            subtitle = QStringLiteral("%1 · Check failed").arg(ver);
            badgeText = QStringLiteral("! Error");
            badgeTone = BadgeTone::Error;
            isErrorSub = true;
        } else if (st->hasUpdate()) {
            const auto target = st->updateTarget();
            subtitle = QStringLiteral("%1 → %2").arg(ver, target->tag);
            badgeText = QStringLiteral("Update");
            badgeTone = BadgeTone::Info;
        } else if (missingDeps) {
            subtitle = QStringLiteral("%1 · Missing system libraries").arg(ver);
            badgeText = QStringLiteral("! Libs");
            badgeTone = BadgeTone::Warning;
            isErrorSub = true;
        } else if (brokenLauncher) {
            subtitle = QStringLiteral("%1 · Launcher needs repair").arg(ver);
            badgeText = QStringLiteral("! Launcher");
            badgeTone = BadgeTone::Warning;
            isErrorSub = true;
        } else if (brokenVdf) {
            subtitle = QStringLiteral("%1 · Steam entry needs repair").arg(ver);
            badgeText = QStringLiteral("! VDF");
            badgeTone = BadgeTone::Warning;
            isErrorSub = true;
        } else if (st->installedIsPreRelease) {
            if (st->stableIsAheadOfInstalled() && st->latestStable.has_value()) {
                subtitle = QStringLiteral("%1 · Stable %2 available").arg(ver, st->latestStable->tag);
            } else if (outdatedLauncher) {
                subtitle = QStringLiteral("%1 · Launcher update available").arg(ver);
            } else {
                subtitle = QStringLiteral("%1 · Up to date").arg(ver);
            }
            badgeText = QStringLiteral("Pre");
            badgeTone = BadgeTone::PreRelease;
        } else if (st->checking) {
            subtitle = QStringLiteral("%1 · Checking...").arg(ver);
            badgeText = QStringLiteral("Stable");
            badgeTone = BadgeTone::Success;
        } else if (outdatedLauncher) {
            subtitle = QStringLiteral("%1 · Launcher update available").arg(ver);
            badgeText = QStringLiteral("Stable");
            badgeTone = BadgeTone::Success;
        } else {
            subtitle = QStringLiteral("%1 · Up to date").arg(ver);
            badgeText = QStringLiteral("Stable");
            badgeTone = BadgeTone::Success;
        }
    }

    item->setData(0, RoleSubtitle, subtitle);
    item->setData(0, RoleBadgeText, badgeText);
    item->setData(0, RoleBadgeTone, static_cast<int>(badgeTone));
    item->setData(0, RoleIsErrorSubtitle, isErrorSub);

    const QString accessibleText = badgeText.isEmpty()
                                       ? QStringLiteral("%1, %2").arg(st->spec.displayName, subtitle)
                                       : QStringLiteral("%1, %2, %3").arg(st->spec.displayName, badgeText, subtitle);
    item->setData(0, Qt::AccessibleTextRole, accessibleText);
    item->setData(0, Qt::AccessibleDescriptionRole, st->statusSummary());
    item->setToolTip(0, QStringLiteral("%1\n%2").arg(st->spec.displayName, subtitle));
}

void MainWindow::onOperationProgressChanged(const QString& appId,
                                            int progressPercent,
                                            const QString& status) {
    if (QTreeWidgetItem* item = m_items.value(appId, nullptr)) {
        item->setData(0, RoleProgress, progressPercent);
        item->setData(0, RoleSubtitle, status);
        item->setData(0, RoleBadgeText,
                      progressPercent >= 0 ? QStringLiteral("%1%").arg(progressPercent)
                                           : QStringLiteral("Busy"));
        item->setData(0, Qt::AccessibleTextRole,
                      QStringLiteral("%1, %2").arg(item->text(0), status));
    }
    if (m_detailWidget->currentAppId() == appId) {
        m_detailWidget->updateProgress(progressPercent, status);
    }
    updateBusyAnimationTimer();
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
    QPoint globalPos;
    if (!item || item->data(0, RoleIsSection).toBool()) {
        // Keyboard context-menu invocation (Menu key / Shift+F10)
        item = m_appTree->currentItem();
        if (!item || item->data(0, RoleIsSection).toBool()) {
            return;
        }
        globalPos = m_appTree->viewport()->mapToGlobal(m_appTree->visualItemRect(item).center());
    } else {
        globalPos = m_appTree->viewport()->mapToGlobal(pos);
    }

    const QString appId = item->data(0, RoleAppId).toString();
    const AppState* st = m_manager->stateFor(appId);
    if (!st) {
        return;
    }
    m_appTree->setCurrentItem(item);

    QMenu menu(this);
    if (st->busy) {
        menu.addAction(GuiTheme::themedIcon(QStringLiteral("process-stop")),
                       QStringLiteral("Cancel Operation"),
                       this, [this, appId]() { m_manager->cancelOperation(appId); });
    } else if (!st->installed) {
        if (st->spec.isSelfApp && !m_manager->paths().isSandboxed && m_manager->needsSelfIntegration()) {
            menu.addAction(GuiTheme::themedIcon(QStringLiteral("download"), QStringLiteral("folder-download")),
                           QStringLiteral("Install to Apps Folder"),
                           this, &MainWindow::onInstallSelfNow);
        } else {
            const QString instLabel = st->spec.trackPreReleases ? QStringLiteral("Install Stable")
                                                                : QStringLiteral("Install");
            QAction* instAct = menu.addAction(
                GuiTheme::themedIcon(QStringLiteral("download"), QStringLiteral("folder-download")),
                instLabel,
                this, [this, appId]() { onInstallStable(appId); });
            instAct->setEnabled(st->canInstallStable());
        }
        if (st->spec.trackPreReleases) {
            const QString preLabel = st->latestPreRelease.has_value()
                                         ? QStringLiteral("Install Pre-release (%1)...").arg(st->latestPreRelease->tag)
                                         : QStringLiteral("Install Pre-release...");
            QAction* preAct = menu.addAction(
                GuiTheme::themedIcon(QStringLiteral("applications-development")),
                preLabel,
                this, [this, appId]() { onInstallPreRelease(appId); });
            preAct->setEnabled(st->canInstallPreRelease());
        }
    } else {
        if (st->canLaunch()) {
            menu.addAction(GuiTheme::themedIcon(QStringLiteral("media-playback-start"), QStringLiteral("system-run")),
                           QStringLiteral("Launch"),
                           this, [this, appId]() { onLaunchApp(appId); });
        }
        if (st->hasUpdate()) {
            menu.addAction(GuiTheme::themedIcon(QStringLiteral("system-software-update")),
                           QStringLiteral("Update"),
                           this, [this, appId]() { onUpdateApp(appId); });
        }
        if (st->installedIsPreRelease) {
            const QString stLabel = st->latestStable.has_value()
                                        ? QStringLiteral("Switch to Stable (%1)...").arg(st->latestStable->tag)
                                        : QStringLiteral("Switch to Stable...");
            QAction* act = menu.addAction(GuiTheme::themedIcon(QStringLiteral("go-previous")),
                                          stLabel,
                                          this, [this, appId]() { onMoveToStable(appId); });
            act->setEnabled(st->canMoveToStable());
        } else if (st->spec.trackPreReleases) {
            QString preLabel = QStringLiteral("Switch to Pre-release...");
            if (st->latestPreRelease.has_value()) {
                const QString suffix = st->preReleaseIsAheadOfStable()
                                           ? QString()
                                           : QStringLiteral(" (older than stable)");
                preLabel = QStringLiteral("Switch to Pre-release (%1)%2...")
                               .arg(st->latestPreRelease->tag, suffix);
            }
            QAction* act = menu.addAction(GuiTheme::themedIcon(QStringLiteral("go-next")),
                                          preLabel,
                                          this, [this, appId]() { onMoveToPreRelease(appId); });
            act->setEnabled(st->canMoveToPreRelease());
        }

        if (st->spec.kind == AppKind::DesktopApp) {
            menu.addAction(GuiTheme::themedIcon(QStringLiteral("tools-wizard"), QStringLiteral("preferences-desktop")),
                           QStringLiteral("Repair App Launcher"),
                           this, [this, appId]() { onRecreateIntegration(appId); });
            if (st->spec.checkSharedLibs) {
                QAction* depsAct = menu.addAction(
                    GuiTheme::themedIcon(QStringLiteral("dialog-information")),
                    QStringLiteral("Check Dependencies"),
                    this, [this, appId]() { onCheckDependencies(appId); });
                depsAct->setEnabled(st->canCheckDependencies());
            }
        } else {
            menu.addAction(GuiTheme::themedIcon(QStringLiteral("tools-wizard"), QStringLiteral("preferences-desktop")),
                           QStringLiteral("Repair Steam Tool Entry"),
                           this, [this, appId]() { onRepairCompatVdf(appId); });
        }

        menu.addAction(GuiTheme::themedIcon(QStringLiteral("folder-open")),
                       QStringLiteral("Open Install Folder"),
                       this, [this, appId]() { onOpenInstallFolder(appId); });
    }

    QAction* checkAct = menu.addAction(
        GuiTheme::themedIcon(QStringLiteral("view-refresh")),
        QStringLiteral("Check for Updates"),
        this, [this, appId]() { onCheckApp(appId); });
    checkAct->setEnabled(!st->busy && !st->checking);

    menu.addAction(GuiTheme::themedIcon(QStringLiteral("internet-web-browser")),
                   QStringLiteral("Open GitHub Releases"),
                   this, [this, repo = st->spec.githubRepo]() {
                       openUrlSafe(QUrl(QStringLiteral("https://github.com/%1/releases").arg(repo)),
                                   QStringLiteral("GitHub releases page"));
                   });

    if (!st->busy && (st->canUninstall() || st->hasDistinctCleanAction())) {
        menu.addSeparator();
        if (st->canUninstall()) {
            menu.addAction(GuiTheme::themedIcon(QStringLiteral("edit-delete")),
                           QStringLiteral("Uninstall..."),
                           this, [this, appId]() { onUninstallApp(appId); });
        }
        if (st->hasDistinctCleanAction()) {
            menu.addAction(GuiTheme::themedIcon(QStringLiteral("edit-clear-all"), QStringLiteral("edit-clear")),
                           st->installed ? QStringLiteral("Remove App & Data...")
                                         : QStringLiteral("Remove Leftover Data..."),
                           this, [this, appId]() { onCleanApp(appId); });
        }
    }

    menu.exec(globalPos);
}

void MainWindow::updateSelfIntegrationBanner() {
    if (m_selfBannerDismissed || m_manager->paths().isSandboxed) {
        m_selfBanner->setVisible(false);
        updateBannerBoxVisibility();
        return;
    }
    QString reason;
    const SelfIntegrationState state = m_manager->selfIntegrationState(&reason);
    switch (state) {
    case SelfIntegrationState::Integrated:
        m_selfBanner->setVisible(false);
        break;
    case SelfIntegrationState::NotInstalled:
        m_selfBanner->setText(
            reason + QStringLiteral(" Copy Frog Tarball to your apps folder and add it to your app menu?"));
        m_selfInstallBtn->setText(QStringLiteral("Install to Apps Folder"));
        m_selfRelaunchBtn->setVisible(false);
        m_selfBanner->setVisible(true);
        break;
    case SelfIntegrationState::RunningOtherCopy:
        m_selfBanner->setText(
            reason + QStringLiteral(" Relaunch the installed copy or replace it with this one?"));
        m_selfInstallBtn->setText(QStringLiteral("Replace with Running Copy"));
        m_selfRelaunchBtn->setVisible(true);
        m_selfBanner->setVisible(true);
        break;
    case SelfIntegrationState::LauncherMissing:
    case SelfIntegrationState::LauncherOutdated:
        m_selfBanner->setText(reason + QStringLiteral(" Recreate its app menu launcher and icon?"));
        m_selfInstallBtn->setText(QStringLiteral("Add to App Menu"));
        m_selfRelaunchBtn->setVisible(false);
        m_selfBanner->setVisible(true);
        break;
    }
    updateBannerBoxVisibility();
}

void MainWindow::updateSelfRestartBanner() {
    if (m_pendingRestartBinPath.isEmpty()) {
        m_selfRestartBanner->setVisible(false);
        updateBannerBoxVisibility();
        return;
    }
    const bool busy = hasActiveOperations();
    m_selfRestartBtn->setEnabled(!busy);
    if (busy) {
        m_selfRestartBanner->setText(
            QStringLiteral("Frog Tarball %1 is installed. Waiting for other active operations to finish before restarting.")
                .arg(m_pendingRestartVersion));
        m_selfRestartBtn->setToolTip(QStringLiteral("Waiting for active downloads to finish..."));
    } else {
        m_selfRestartBanner->setText(
            QStringLiteral("Frog Tarball %1 has been installed. Restart now to use the new version.")
                .arg(m_pendingRestartVersion));
        m_selfRestartBtn->setToolTip(QStringLiteral("Relaunch Frog Tarball %1").arg(m_pendingRestartVersion));
    }
    updateBannerBoxVisibility();
}

void MainWindow::updateLauncherNoticeBanner() {
    if (m_launcherBannerDismissed) {
        m_launcherNoticeBanner->setVisible(false);
        updateBannerBoxVisibility();
        return;
    }

    QStringList brokenNames;
    QStringList outdatedNames;
    for (const auto& st : m_manager->states()) {
        if (!st.installed || st.busy || st.spec.kind != AppKind::DesktopApp) {
            continue;
        }
        // Avoid duplicating the first-run banner when it's already addressing Frog Tarball itself
        if (st.spec.isSelfApp && !m_selfBanner->isHidden()) {
            continue;
        }
        if (!st.integration.isComplete()) {
            brokenNames << st.spec.displayName;
        } else if (st.integration.isOutdated()) {
            outdatedNames << st.spec.displayName;
        }
    }

    const QStringList affected = brokenNames + outdatedNames;
    if (affected.isEmpty()) {
        m_launcherNoticeBanner->setVisible(false);
        updateBannerBoxVisibility();
        return;
    }

    auto formatNameList = [](const QStringList& names) {
        if (names.size() == 1) {
            return names.first();
        }
        if (names.size() == 2) {
            return QStringLiteral("%1 and %2").arg(names[0], names[1]);
        }
        QStringList head = names.mid(0, names.size() - 1);
        return QStringLiteral("%1, and %2").arg(head.join(QStringLiteral(", ")), names.last());
    };

    const QString joined = formatNameList(affected);
    const bool anyBroken = !brokenNames.isEmpty();
    if (anyBroken) {
        m_launcherNoticeBanner->setSeverity(BannerSeverity::Warning);
        m_launcherNoticeBanner->setText(
            affected.size() == 1
                ? QStringLiteral("App launcher or icon needs repair for %1.").arg(joined)
                : QStringLiteral("App launchers or icons need repair for %1.").arg(joined));
        m_launcherNoticeBtn->setText(
            affected.size() == 1 ? QStringLiteral("Repair Launcher")
                                 : QStringLiteral("Repair Launchers"));
    } else {
        m_launcherNoticeBanner->setSeverity(BannerSeverity::Info);
        m_launcherNoticeBanner->setText(
            affected.size() == 1
                ? QStringLiteral("An updated app launcher or icon is available for %1.").arg(joined)
                : QStringLiteral("Updated app launchers or icons are available for %1.").arg(joined));
        m_launcherNoticeBtn->setText(
            affected.size() == 1 ? QStringLiteral("Update Launcher")
                                 : QStringLiteral("Update Launchers"));
    }
    m_launcherNoticeBanner->setVisible(true);
    updateBannerBoxVisibility();
}

void MainWindow::updateBannerBoxVisibility() {
    if (!m_bannerBox) {
        return;
    }
    const bool anyVisible =
        (m_sandboxBanner && !m_sandboxBanner->isHidden()) ||
        (m_selfBanner && !m_selfBanner->isHidden()) ||
        (m_selfRestartBanner && !m_selfRestartBanner->isHidden()) ||
        (m_launcherNoticeBanner && !m_launcherNoticeBanner->isHidden());
    m_bannerBox->setVisible(anyVisible);
}

void MainWindow::updateBusyAnimationTimer() {
    bool needAnim = false;
    const bool animAllowed =
        style() && style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, this) > 0;
    if (animAllowed) {
        for (const auto& st : m_manager->states()) {
            if (st.busy && st.progressPercent < 0) {
                needAnim = true;
                break;
            }
        }
    }
    if (needAnim && !m_busyAnimTimer->isActive()) {
        m_busyAnimTimer->start();
    } else if (!needAnim && m_busyAnimTimer->isActive()) {
        m_busyAnimTimer->stop();
    }
}

bool MainWindow::hasActiveOperations() const {
    return activeOperationCount() > 0;
}

int MainWindow::activeOperationCount() const {
    int count = 0;
    for (const auto& st : m_manager->states()) {
        if (st.busy) {
            ++count;
        }
    }
    return count;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (hasActiveOperations()) {
        const bool ok = GuiTheme::confirmAction(
            this,
            QMessageBox::Question,
            QStringLiteral("Operation in Progress"),
            QStringLiteral("A download or installation is currently running.\n\n"
                           "Cancel it and close Frog Tarball?"),
            QStringLiteral("Cancel && Close"),
            QStringLiteral("Keep Running"),
            true);
        if (!ok) {
            event->ignore();
            return;
        }
    }
    saveUiSettings();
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
    if (appId == QStringLiteral("frog-tarball")) {
        updateSelfIntegrationBanner();
    }
    updateLauncherNoticeBanner();
    updateSelfRestartBanner();
    updateBusyAnimationTimer();
}

void MainWindow::onIconCached(const QString& appId) {
    GuiTheme::invalidateAppIconCache(appId);
    updateListItem(appId);
    if (m_detailWidget->currentAppId() == appId) {
        m_detailWidget->refreshIcon();
    }
}

void MainWindow::onAllChecksFinished() {
    updateToolbarState();
    int updates = 0;
    int failed = 0;
    for (const auto& st : m_manager->states()) {
        if (st.fetchError) {
            ++failed;
        } else if (st.hasUpdate()) {
            ++updates;
        }
    }
    const QString timeStr = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    const auto plural = [](int n, const QString& singular, const QString& pluralWord) {
        return n == 1 ? QStringLiteral("1 %1").arg(singular)
                      : QStringLiteral("%1 %2").arg(n).arg(pluralWord);
    };

    if (failed > 0 && updates > 0) {
        statusBar()->showMessage(
            QStringLiteral("Checked at %1 — %2 available, %3 failed.")
                .arg(timeStr,
                     plural(updates, QStringLiteral("update"), QStringLiteral("updates")),
                     plural(failed, QStringLiteral("check"), QStringLiteral("checks"))));
    } else if (failed > 0) {
        statusBar()->showMessage(
            QStringLiteral("Checked at %1 — %2 failed (check your connection or Activity Log).")
                .arg(timeStr, plural(failed, QStringLiteral("check"), QStringLiteral("checks"))));
    } else if (updates > 0) {
        statusBar()->showMessage(
            QStringLiteral("Checked at %1 — %2 available.")
                .arg(timeStr, plural(updates, QStringLiteral("update"), QStringLiteral("updates"))));
    } else {
        statusBar()->showMessage(
            QStringLiteral("Checked at %1 — All installed software is up to date.").arg(timeStr));
    }
}

void MainWindow::onOperationFinished(const QString& appId, bool success, const QString& message) {
    GuiTheme::invalidateAppIconCache(appId);
    const AppState* st = m_manager->stateFor(appId);
    const QString appName = st ? st->spec.displayName : appId;

    if (success && st && st->spec.kind == AppKind::SteamCompatTool &&
        m_detailWidget->currentAppId() == appId) {
        m_detailWidget->showSteamRestartNotice(appName);
    }

    // Handle quit after uninstalling/removing Frog Tarball itself
    if (m_quitAfterSelfRemoval && appId == QStringLiteral("frog-tarball")) {
        m_quitAfterSelfRemoval = false;
        if (success) {
            close();
            return;
        }
    }

    // Coalesce batch Repair All App Launchers feedback
    if (m_batchRepairIds.remove(appId)) {
        if (success) {
            ++m_batchRepairSucceeded;
        } else {
            ++m_batchRepairFailed;
        }
        if (m_batchRepairIds.isEmpty()) {
            const QString summary =
                m_batchRepairFailed == 0
                    ? QStringLiteral("Repaired app launchers for %1 %2.")
                          .arg(m_batchRepairSucceeded)
                          .arg(m_batchRepairSucceeded == 1 ? QStringLiteral("app") : QStringLiteral("apps"))
                    : QStringLiteral("Repaired %1 app launchers (%2 failed — check Activity Log).")
                          .arg(m_batchRepairSucceeded)
                          .arg(m_batchRepairFailed);
            statusBar()->showMessage(summary, 8000);
            m_batchRepairSucceeded = 0;
            m_batchRepairFailed = 0;
        }
        return;
    }

    // Coalesce batch Update All errors so we never stack modal warning dialogs mid-batch
    if (m_batchUpdateIds.remove(appId)) {
        if (!success && !message.contains(QStringLiteral("cancelled"), Qt::CaseInsensitive)) {
            ++m_batchUpdateFailures;
        }
        if (m_batchUpdateIds.isEmpty()) {
            if (m_batchUpdateFailures > 0) {
                statusBar()->showMessage(
                    QStringLiteral("Update All finished with %1 %2 — check highlighted apps or Activity Log.")
                        .arg(m_batchUpdateFailures)
                        .arg(m_batchUpdateFailures == 1 ? QStringLiteral("error") : QStringLiteral("errors")),
                    10000);
            } else {
                statusBar()->showMessage(QStringLiteral("All selected updates completed."), 8000);
            }
            m_batchUpdateFailures = 0;
        }
        return;
    }

    const QString statusMsg =
        message.contains(appName, Qt::CaseInsensitive)
            ? message
            : QStringLiteral("%1: %2").arg(appName, message);
    statusBar()->showMessage(statusMsg, 8000);

    if (!success && !message.contains(QStringLiteral("cancelled"), Qt::CaseInsensitive)) {
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Operation Failed"), statusMsg,
                        QMessageBox::Ok, this);
        box.exec();
    }
}

void MainWindow::onManualDepCheckFinished(const QString& appId, bool ok, const QString& summary) {
    Q_UNUSED(appId);
    Q_UNUSED(ok);
    statusBar()->showMessage(summary, 7000);
}

void MainWindow::onSelfUpdateCompleted(const QString& newBinaryPath, const QString& newVersion) {
    if (m_manager->paths().isSandboxed) {
        return;
    }
    m_pendingRestartBinPath = newBinaryPath;
    m_pendingRestartVersion = newVersion;
    m_selfRestartBanner->setVisible(true);
    updateSelfRestartBanner();
}

void MainWindow::onRestartForSelfUpdate() {
    if (m_pendingRestartBinPath.isEmpty() || hasActiveOperations()) {
        return;
    }
    emit aboutToRelaunch();
    if (!QProcess::startDetached(m_pendingRestartBinPath, {})) {
        const QString err = QStringLiteral("Failed to launch %1. Please restart Frog Tarball manually.")
                                .arg(m_pendingRestartBinPath);
        QMessageBox::warning(this, QStringLiteral("Restart Failed"), err);
        onLogMessage(QStringLiteral("frog-tarball"), QStringLiteral("Error: %1").arg(err));
        return;
    }
    close();
}

void MainWindow::onLogMessage(const QString& appId, const QString& message) {
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_logView->appendPlainText(QStringLiteral("[%1] [%2] %3").arg(ts, appId, message));
    const bool isWarnOrErr =
        message.startsWith(QStringLiteral("Warning:"), Qt::CaseInsensitive) ||
        message.startsWith(QStringLiteral("Error:"), Qt::CaseInsensitive) ||
        message.contains(QStringLiteral("failed"), Qt::CaseInsensitive);
    if (isWarnOrErr && !m_logContainer->isVisible()) {
        ++m_unreadLogWarnings;
        updateLogToggleLabel();
    }
}

void MainWindow::onInstallStable(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->latestStable.has_value()) return;
    m_manager->installOrSwitch(appId, TargetChannel::Stable);
}

void MainWindow::onInstallPreRelease(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->latestPreRelease.has_value()) return;

    const bool ok = GuiTheme::confirmAction(
        this,
        QMessageBox::Question,
        QStringLiteral("Install Pre-release"),
        QStringLiteral("Install pre-release %1 of %2?\n\nPre-releases are test builds and may be unstable.")
            .arg(st->latestPreRelease->tag, st->spec.displayName),
        QStringLiteral("Install Pre-release"),
        QStringLiteral("Cancel"),
        false);
    if (ok) {
        m_manager->installOrSwitch(appId, TargetChannel::PreRelease);
    }
}

void MainWindow::onUpdateApp(const QString& appId) {
    m_manager->updateApp(appId);
}

void MainWindow::onLaunchApp(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->canLaunch()) {
        return;
    }
    const QString binPath = QDir(st->installPath).filePath(st->spec.binaryRelPath);
    if (!QFileInfo::exists(binPath)) {
        statusBar()->showMessage(
            QStringLiteral("Couldn't launch %1: executable not found at %2.")
                .arg(st->spec.displayName, binPath),
            8000);
        return;
    }
    if (QProcess::startDetached(binPath, {}, st->installPath)) {
        statusBar()->showMessage(QStringLiteral("Launched %1.").arg(st->spec.displayName), 4000);
    } else {
        const QString err = QStringLiteral("Failed to launch %1 (%2).").arg(st->spec.displayName, binPath);
        statusBar()->showMessage(err, 8000);
        onLogMessage(appId, QStringLiteral("Error: %1").arg(err));
    }
}

void MainWindow::onMoveToPreRelease(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->latestPreRelease.has_value()) return;

    QString msg = QStringLiteral("Switch %1 from %2 (stable) to pre-release %3?")
                      .arg(st->spec.displayName, st->installedVersion, st->latestPreRelease->tag);
    if (!st->preReleaseIsAheadOfStable()) {
        msg += QStringLiteral("\n\nNote: This pre-release is older than the latest stable release.");
    }
    const bool ok = GuiTheme::confirmAction(
        this,
        QMessageBox::Question,
        QStringLiteral("Switch to Pre-release"),
        msg,
        QStringLiteral("Switch to Pre-release"),
        QStringLiteral("Cancel"),
        !st->preReleaseIsAheadOfStable());
    if (ok) {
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
    const bool ok = GuiTheme::confirmAction(
        this,
        QMessageBox::Question,
        QStringLiteral("Switch to Stable"),
        msg,
        QStringLiteral("Switch to Stable"),
        QStringLiteral("Cancel"),
        !st->stableIsAheadOfInstalled());
    if (ok) {
        m_manager->installOrSwitch(appId, TargetChannel::Stable);
    }
}

void MainWindow::onRecreateIntegration(const QString& appId) {
    m_manager->recreateIntegration(appId);
}

void MainWindow::onRepairCompatVdf(const QString& appId) {
    m_manager->repairCompatToolVdf(appId);
}

void MainWindow::onRecreateAllIntegrations() {
    m_batchRepairIds.clear();
    m_batchRepairSucceeded = 0;
    m_batchRepairFailed = 0;
    for (const auto& st : m_manager->states()) {
        if (st.canRecreateIntegration()) {
            m_batchRepairIds.insert(st.spec.id);
        }
    }
    if (m_batchRepairIds.isEmpty()) {
        statusBar()->showMessage(QStringLiteral("No installed desktop applications to repair."), 5000);
        return;
    }
    m_manager->recreateAllIntegrations();
}

void MainWindow::onRepairOutdatedLaunchers() {
    m_batchRepairIds.clear();
    m_batchRepairSucceeded = 0;
    m_batchRepairFailed = 0;
    QStringList ids;
    for (const auto& st : m_manager->states()) {
        if (!st.canRecreateIntegration() || !st.integration.needsAttention()) {
            continue;
        }
        if (st.spec.isSelfApp && !m_selfBanner->isHidden()) {
            continue;
        }
        ids << st.spec.id;
    }
    if (ids.isEmpty()) {
        updateLauncherNoticeBanner();
        return;
    }
    for (const QString& id : ids) {
        m_batchRepairIds.insert(id);
    }
    for (const QString& id : ids) {
        m_manager->recreateIntegration(id);
    }
}

void MainWindow::onOpenInstallFolder(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->installed || st->installPath.isEmpty()) {
        return;
    }
    openUrlSafe(QUrl::fromLocalFile(st->installPath),
                QStringLiteral("%1 install folder").arg(st->spec.displayName));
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
        QStringLiteral("Checking shared libraries for %1...").arg(st->spec.displayName),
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
                     "Other Proton builds in your Steam compatibility tools folder will not be touched. "
                     "Restart Steam afterward to refresh its compatibility tool list.")
                     .arg(st->spec.displayName, st->installPath);
    } else if (st->spec.isSelfApp) {
        prompt = QStringLiteral(
                     "Remove Frog Tarball from %1 along with its app launcher and icon?\n\n"
                     "Frog Tarball will close afterward. Your other managed apps, Proton builds, and settings will not be deleted.")
                     .arg(st->installPath);
    } else {
        prompt = QStringLiteral(
                     "Remove %1 from %2 along with its app launcher and icon?\n\n"
                     "Your accounts, logins, and settings will be kept.")
                     .arg(st->spec.displayName, st->installPath);
    }

    const bool ok = GuiTheme::confirmAction(
        this,
        QMessageBox::Question,
        QStringLiteral("Uninstall %1").arg(st->spec.displayName),
        prompt,
        QStringLiteral("Uninstall"),
        QStringLiteral("Cancel"),
        true);
    if (ok) {
        m_quitAfterSelfRemoval = st->spec.isSelfApp && !m_manager->paths().isSandboxed;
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
            QStringLiteral("Remove %1 Data").arg(st->spec.displayName),
            QStringLiteral("No files or configuration directories were found for %1.")
                .arg(st->spec.displayName));
        return;
    }

    QStringList bulletList;
    for (const QString& p : targets) {
        bulletList << (QStringLiteral("  • ") + p);
    }

    QString lead;
    if (st->spec.isSelfApp) {
        lead = QStringLiteral(
            "This will remove Frog Tarball AND permanently erase its settings and cache (Frog Tarball will close afterward; "
            "Ferdium, Heroic, Teams, and Steam Proton builds are not touched).\n\nFiles and folders to delete:");
    } else if (st->installed) {
        lead = QStringLiteral(
                   "This removes %1 AND permanently erases its accounts, logins, and settings (cannot be undone).\n\n"
                   "Files and folders to delete:")
                   .arg(st->spec.displayName);
    } else {
        lead = QStringLiteral(
                   "This permanently deletes the leftover data and configuration folders for %1 (cannot be undone).\n\n"
                   "Files and folders to delete:")
                   .arg(st->spec.displayName);
    }

    QString note;
    if (st->spec.id == QStringLiteral("heroic")) {
        note = QStringLiteral("\n\nNote: Your downloaded games (e.g. ~/Games/Heroic) are NOT deleted.");
    } else if (st->spec.kind == AppKind::SteamCompatTool) {
        note = QStringLiteral("\n\nNote: Other Proton folders in Steam are NOT deleted.");
    }

    const QString title = st->installed
                              ? QStringLiteral("Remove %1 and Its Data").arg(st->spec.displayName)
                              : QStringLiteral("Remove Leftover Data for %1").arg(st->spec.displayName);
    const bool ok = GuiTheme::confirmAction(
        this,
        QMessageBox::Warning,
        title,
        QStringLiteral("%1\n\n%2%3").arg(lead, bulletList.join(QLatin1Char('\n')), note),
        QStringLiteral("Delete Everything"),
        QStringLiteral("Cancel"),
        true);

    if (ok) {
        m_quitAfterSelfRemoval = st->spec.isSelfApp && !m_manager->paths().isSandboxed;
        m_manager->cleanApp(appId);
    }
}

void MainWindow::onUpdateAll() {
    m_batchUpdateIds.clear();
    m_batchUpdateFailures = 0;
    QStringList toUpdate;
    for (const auto& st : m_manager->states()) {
        if (st.hasUpdate() && !st.busy) {
            toUpdate.push_back(st.spec.id);
        }
    }
    if (toUpdate.size() > 1) {
        for (const QString& id : toUpdate) {
            m_batchUpdateIds.insert(id);
        }
    }
    for (const QString& id : toUpdate) {
        m_manager->updateApp(id);
    }
}

void MainWindow::onCancelAll() {
    m_batchUpdateIds.clear();
    m_batchUpdateFailures = 0;
    m_manager->cancelAllOperations();
}

void MainWindow::onOpenSettings() {
    const bool sandboxed = m_manager->paths().isSandboxed;
    if (!sandboxed && hasActiveOperations()) {
        QMessageBox::information(
            this,
            QStringLiteral("Operation in Progress"),
            QStringLiteral("Please wait for active downloads or installations to finish before changing folders."));
        return;
    }

    SettingsDialog dlg(m_manager->paths(), sandboxed, this);
    if (dlg.exec() == QDialog::Accepted && !sandboxed) {
        Paths::saveUserSettings(dlg.appsDir(), dlg.compatToolsDir());
        GuiTheme::invalidateAppIconCache();
        m_manager->setPaths(Paths::fromUserSettings());
        m_launcherBannerDismissed = false;
        updateSelfIntegrationBanner();
        updateLauncherNoticeBanner();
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

    GuiTheme::invalidateAppIconCache(QStringLiteral("frog-tarball"));
    updateSelfIntegrationBanner();
    statusBar()->showMessage(QStringLiteral("Frog Tarball is installed and added to your app menu."), 8000);

    const QString runningBin = QCoreApplication::applicationFilePath();
    if (QFileInfo(runningBin).canonicalFilePath() != QFileInfo(installedBin).canonicalFilePath()) {
        const bool relaunch = GuiTheme::confirmAction(
            this,
            QMessageBox::Information,
            QStringLiteral("Frog Tarball Installed"),
            QStringLiteral("Frog Tarball was copied to:\n%1\n\nIts app menu launcher and icon were created.\n\n"
                           "Relaunch from the installed location now?")
                .arg(installedBin),
            QStringLiteral("Relaunch Now"),
            QStringLiteral("Later"),
            false);
        if (relaunch) {
            emit aboutToRelaunch();
            if (!QProcess::startDetached(installedBin, {})) {
                QMessageBox::warning(
                    this,
                    QStringLiteral("Relaunch Failed"),
                    QStringLiteral("Couldn't start %1 automatically. You can launch Frog Tarball from your app menu.")
                        .arg(installedBin));
                return;
            }
            close();
        }
    }
}

void MainWindow::onRelaunchInstalledSelf() {
    const auto selfSpec = AppRegistry::findById(QStringLiteral("frog-tarball"));
    if (!selfSpec.has_value()) {
        return;
    }
    const QString installedBin =
        QDir(m_manager->paths().appInstallDir(selfSpec->installFolder)).filePath(selfSpec->binaryRelPath);
    if (!QFileInfo::exists(installedBin)) {
        onInstallSelfNow();
        return;
    }
    emit aboutToRelaunch();
    if (!QProcess::startDetached(installedBin, {})) {
        QMessageBox::warning(
            this,
            QStringLiteral("Relaunch Failed"),
            QStringLiteral("Couldn't launch %1.").arg(installedBin));
        return;
    }
    close();
}

void MainWindow::onShowAbout() {
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("About Frog Tarball"));
    box.setIconPixmap(QIcon(QStringLiteral(":/icons/frog-tarball.svg")).pixmap(64, 64));
    box.setTextFormat(Qt::RichText);
    box.setText(
        QStringLiteral(
            "<h3>Frog Tarball v%1</h3>"
            "<p>A small, native Linux manager for clean upstream GitHub tarball apps and rolling Steam Proton builds "
            "— no Flatpaks, AppImages, Snaps, or manual <code>.desktop</code> file chores required.</p>"
            "<p>Manages a curated set of tested apps so archive layouts, icons, and cleanup paths stay predictable.</p>"
            "<p>Built with C++20, Qt 6, and libarchive.<br>"
            "Licensed under GPL-3.0-or-later.<br>"
            "<a href=\"https://github.com/williamloures/frog-tarball\">github.com/williamloures/frog-tarball</a></p>")
            .arg(QStringLiteral(FROG_TARBALL_VERSION)));
    box.setStandardButtons(QMessageBox::Ok);
    box.exec();
}

void MainWindow::updateToolbarState() {
    bool anyChecking = false;
    int updatableCount = 0;
    int integrableCount = 0;
    QStringList updateQueueLines;

    for (const auto& st : m_manager->states()) {
        if (st.checking) anyChecking = true;
        if (st.hasUpdate() && !st.busy) {
            ++updatableCount;
            if (const auto target = st.updateTarget(); target.has_value()) {
                const QString cur = st.installedVersion.isEmpty() ? QStringLiteral("installed") : st.installedVersion;
                updateQueueLines << QStringLiteral("• %1: %2 → %3").arg(st.spec.displayName, cur, target->tag);
            }
        }
        if (st.canRecreateIntegration()) ++integrableCount;
    }

    m_refreshAction->setEnabled(!anyChecking);
    m_statusBusyBar->setVisible(anyChecking);
    m_updateAllAction->setEnabled(updatableCount > 0);
    m_updateAllAction->setText(updatableCount > 0
                                   ? QStringLiteral("Update All (%1)").arg(updatableCount)
                                   : QStringLiteral("Update All"));
    m_updateAllAction->setToolTip(
        updatableCount > 0
            ? QStringLiteral("Update all pending software (Ctrl+Shift+U):\n%1").arg(updateQueueLines.join(QLatin1Char('\n')))
            : QStringLiteral("All installed software is up to date (Ctrl+Shift+U)"));

    m_cancelAllAction->setVisible(activeOperationCount() >= 2);
    m_recreateAllAct->setEnabled(integrableCount > 0);
}

} // namespace tu
