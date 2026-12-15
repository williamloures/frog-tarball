#include "gui/MainWindow.h"

#include "gui/SettingsDialog.h"

#include <QApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QHBoxLayout>
#include <QIcon>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QStatusBar>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>

namespace tu {

namespace {

QLabel* makeSectionHeader(const QString& title, QWidget* parent) {
    auto* lbl = new QLabel(title, parent);
    QFont f = lbl->font();
    f.setBold(true);
    f.setPointSize(f.pointSize() + 1);
    lbl->setFont(f);
    lbl->setContentsMargins(2, 6, 2, 2);
    return lbl;
}

} // namespace

MainWindow::MainWindow(AppManager* manager, QWidget* parent)
    : QMainWindow(parent), m_manager(manager) {
    setWindowTitle(m_manager->paths().isSandboxed
                       ? QStringLiteral("Frog Tarball [SANDBOX]")
                       : QStringLiteral("Frog Tarball"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/frog-tarball.svg")));
    resize(960, 740);

    // Toolbar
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

    m_updateAllAction = toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("system-software-update")),
        QStringLiteral("Update All"),
        this, &MainWindow::onUpdateAll);
    m_updateAllAction->setEnabled(false);

    toolbar->addSeparator();
    toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("folder-open")),
        QStringLiteral("Open Apps Folder"),
        this, [this]() {
            QDir().mkpath(m_manager->paths().appsDir);
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_manager->paths().appsDir));
        });

    toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("applications-games")),
        QStringLiteral("Open Proton Folder"),
        this, [this]() {
            QDir().mkpath(m_manager->paths().compatToolsDir);
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_manager->paths().compatToolsDir));
        });

    toolbar->addSeparator();
    m_settingsAction = toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("configure")),
        QStringLiteral("Settings"),
        this, &MainWindow::onOpenSettings);
    if (m_manager->paths().isSandboxed) {
        m_settingsAction->setEnabled(false);
        m_settingsAction->setToolTip(QStringLiteral("Disabled in --root sandbox mode"));
    }

    // Central widget
    auto* central = new QWidget(this);
    auto* mainLayout = new QVBoxLayout(central);
    mainLayout->setContentsMargins(12, 12, 12, 12);
    mainLayout->setSpacing(10);

    if (m_manager->paths().isSandboxed) {
        auto* banner = new QFrame(central);
        banner->setFrameShape(QFrame::StyledPanel);
        banner->setStyleSheet(QStringLiteral(
            "QFrame { background-color: #4a3800; border: 1px solid #d4a017; border-radius: 5px; } "
            "QLabel { color: #ffe89e; font-weight: 600; }"));
        auto* bannerLayout = new QHBoxLayout(banner);
        bannerLayout->setContentsMargins(10, 6, 10, 6);
        auto* bannerLbl = new QLabel(
            QStringLiteral("SANDBOX MODE — Apps, configs, .desktop files, icons, and Proton tools are isolated to: %1")
                .arg(m_manager->paths().sandboxRoot),
            banner);
        bannerLbl->setWordWrap(true);
        bannerLayout->addWidget(bannerLbl);
        mainLayout->addWidget(banner);
    }

    // First-run / self-integration banner (only shown when outside sandbox and not installed/integrated)
    m_selfBanner = new QFrame(central);
    m_selfBanner->setFrameShape(QFrame::StyledPanel);
    m_selfBanner->setStyleSheet(QStringLiteral(
        "QFrame { background-color: #16324f; border: 1px solid #38bdf8; border-radius: 5px; } "
        "QLabel { color: #e0f2fe; font-weight: 500; }"));
    auto* selfLayout = new QHBoxLayout(m_selfBanner);
    selfLayout->setContentsMargins(10, 6, 10, 6);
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

    auto* scrollArea = new QScrollArea(central);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);

    auto* listContainer = new QWidget(scrollArea);
    auto* listLayout = new QVBoxLayout(listContainer);
    listLayout->setContentsMargins(0, 0, 4, 0);
    listLayout->setSpacing(10);

    auto addCardsForKind = [&](AppKind kind, const QString& heading) {
        bool headerAdded = false;
        for (const auto& st : m_manager->states()) {
            if (st.spec.kind != kind) {
                continue;
            }
            if (!headerAdded) {
                listLayout->addWidget(makeSectionHeader(heading, listContainer));
                headerAdded = true;
            }
            auto* card = new AppCardWidget(st.spec, m_manager, listContainer);
            card->updateState(st);

            connect(card, &AppCardWidget::installStableRequested, this, &MainWindow::onInstallStable);
            connect(card, &AppCardWidget::installPreReleaseRequested, this, &MainWindow::onInstallPreRelease);
            connect(card, &AppCardWidget::updateRequested, this, &MainWindow::onUpdateApp);
            connect(card, &AppCardWidget::moveToPreReleaseRequested, this, &MainWindow::onMoveToPreRelease);
            connect(card, &AppCardWidget::moveToStableRequested, this, &MainWindow::onMoveToStable);
            connect(card, &AppCardWidget::uninstallRequested, this, &MainWindow::onUninstallApp);
            connect(card, &AppCardWidget::cleanRequested, this, &MainWindow::onCleanApp);
            connect(card, &AppCardWidget::cancelRequested, m_manager, &AppManager::cancelOperation);
            connect(card, &AppCardWidget::openReleasesRequested, this,
                    [](const QString& url) { QDesktopServices::openUrl(QUrl(url)); });

            m_cards.insert(st.spec.id, card);
            listLayout->addWidget(card);
        }
    };

    addCardsForKind(AppKind::DesktopApp, QStringLiteral("Desktop Applications"));
    addCardsForKind(AppKind::SteamCompatTool, QStringLiteral("Steam Compatibility Tools (Proton)"));
    listLayout->addStretch();

    scrollArea->setWidget(listContainer);
    mainLayout->addWidget(scrollArea, 1);
    setCentralWidget(central);

    connect(m_manager, &AppManager::appStateChanged, this, &MainWindow::onAppStateChanged);
    connect(m_manager, &AppManager::iconCached, this, &MainWindow::onIconCached);
    connect(m_manager, &AppManager::allChecksFinished, this, &MainWindow::onAllChecksFinished);
    connect(m_manager, &AppManager::operationFinished, this, &MainWindow::onOperationFinished);
    connect(m_manager, &AppManager::selfUpdateCompleted, this, &MainWindow::onSelfUpdateCompleted);

    updateSelfIntegrationBanner();

    statusBar()->showMessage(QStringLiteral("Checking GitHub releases..."));
    m_manager->fetchCardIcons();
    m_manager->checkAll();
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
    if (auto* card = m_cards.value(appId, nullptr)) {
        if (const AppState* st = m_manager->stateFor(appId)) {
            card->updateState(*st);
        }
    }
    updateToolbarState();
    updateSelfIntegrationBanner();
}

void MainWindow::onIconCached(const QString& appId) {
    if (auto* card = m_cards.value(appId, nullptr)) {
        card->refreshIcon();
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
    const auto ans = QMessageBox::question(this, QStringLiteral("Move to Pre-release"), msg);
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
    const auto ans = QMessageBox::question(this, QStringLiteral("Move to Stable"), msg);
    if (ans == QMessageBox::Yes) {
        m_manager->installOrSwitch(appId, TargetChannel::Stable);
    }
}

void MainWindow::onUninstallApp(const QString& appId) {
    const AppState* st = m_manager->stateFor(appId);
    if (!st || !st->installed) return;

    QString prompt;
    if (st->spec.kind == AppKind::SteamCompatTool) {
        prompt = QStringLiteral(
                     "Remove %1 from:\n%2\n\n"
                     "Other compatibility tools (such as 'Proton-CachyOS Latest-x86_64_v3') will not be touched. "
                     "Restart Steam afterward to refresh its compatibility tool list.")
                     .arg(st->spec.displayName, st->managedCompatPaths.join(QLatin1Char('\n')));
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
        note = QStringLiteral("\n\nNote: Unmanaged compatibility tools (such as 'Proton-CachyOS Latest-x86_64_v3') are NOT deleted.");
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
    bool anyUpdatable = false;
    for (const auto& st : m_manager->states()) {
        if (st.checking) anyChecking = true;
        if (st.hasUpdate() && !st.busy) anyUpdatable = true;
    }
    m_refreshAction->setEnabled(!anyChecking);
    m_updateAllAction->setEnabled(anyUpdatable);
}

} // namespace tu
