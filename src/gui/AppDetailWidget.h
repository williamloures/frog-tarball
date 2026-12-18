#pragma once

#include "core/AppManager.h"
#include "gui/GuiWidgets.h"

#include <QAction>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QWidget>

namespace tu {

class AppDetailWidget : public QWidget {
    Q_OBJECT
public:
    explicit AppDetailWidget(const AppManager* manager, QWidget* parent = nullptr);

    void setAppState(const AppState& state);
    void updateProgress(int progressPercent, const QString& status);
    void refreshIcon();
    void showSteamRestartNotice(const QString& appDisplayName);
    void setTechnicalDetailsExpanded(bool expanded);
    bool isTechnicalDetailsExpanded() const;
    void focusPrimaryAction();

    QString currentAppId() const { return m_currentAppId; }
    int recommendedMinimumWidth() const;

signals:
    void installSelfRequested();
    void installStableRequested(const QString& appId);
    void installPreReleaseRequested(const QString& appId);
    void updateRequested(const QString& appId);
    void launchRequested(const QString& appId);
    void moveToPreReleaseRequested(const QString& appId);
    void moveToStableRequested(const QString& appId);
    void recreateIntegrationRequested(const QString& appId);
    void repairCompatVdfRequested(const QString& appId);
    void checkDependenciesRequested(const QString& appId);
    void openInstallFolderRequested(const QString& appId);
    void checkAppRequested(const QString& appId);
    void uninstallRequested(const QString& appId);
    void cleanRequested(const QString& appId);
    void cancelRequested(const QString& appId);
    void dismissErrorRequested(const QString& appId);
    void openActivityLogRequested();
    void openReleasesRequested(const QString& url);
    void technicalDetailsToggled(bool expanded);

protected:
    void changeEvent(QEvent* event) override;

private:
    void updateSummaryPalette();
    void refreshInfoBanner(const AppState& st);

    const AppManager* m_manager = nullptr;
    QString m_currentAppId;
    QString m_releasesUrl;
    QString m_lastDepSummary;
    bool m_wasBusy = false;
    QHash<QString, QString> m_steamRestartNotices;

    // Header
    IconWidget* m_iconWidget = nullptr;
    QLabel* m_titleLabel = nullptr;
    StatusBadge* m_channelBadge = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QPushButton* m_releasesBtn = nullptr;

    // Uniform QPushButton action bar
    QWidget* m_actionBar = nullptr;
    QPushButton* m_installSelfBtn = nullptr;
    QPushButton* m_installStableBtn = nullptr;
    QPushButton* m_updateBtn = nullptr;
    QPushButton* m_launchBtn = nullptr;
    QPushButton* m_moveToStableBtn = nullptr;
    QPushButton* m_repairBtn = nullptr;
    bool m_repairIsCompatVdf = false;
    QPushButton* m_manageBtn = nullptr;
    QMenu* m_manageMenu = nullptr;
    QAction* m_installSelfAct = nullptr;
    QAction* m_launchAct = nullptr;
    QAction* m_installPreAct = nullptr;
    QAction* m_moveToPreAct = nullptr;
    QAction* m_moveToStableAct = nullptr;
    QAction* m_recreateLauncherAct = nullptr;
    QAction* m_repairVdfAct = nullptr;
    QAction* m_checkDepsAct = nullptr;
    QAction* m_openFolderAct = nullptr;
    QAction* m_checkAppAct = nullptr;
    QAction* m_destructiveSep = nullptr;
    QAction* m_uninstallAct = nullptr;
    QAction* m_cleanAct = nullptr;

    // Busy progress row
    QWidget* m_progressRow = nullptr;
    QProgressBar* m_progressBar = nullptr;
    ElidedLabel* m_progressLabel = nullptr;
    QPushButton* m_cancelBtn = nullptr;

    // Palette-aware actionable inline banners
    InlineBanner* m_errorBanner = nullptr;
    InlineBanner* m_depWarningBanner = nullptr;
    InlineBanner* m_infoBanner = nullptr;
    QPushButton* m_infoDismissBtn = nullptr;

    // Releases group (flat QGroupBox)
    QFormLayout* m_releasesForm = nullptr;
    QLabel* m_installedValue = nullptr;
    QLabel* m_stableValue = nullptr;
    QLabel* m_preKeyLabel = nullptr;
    QLabel* m_preValue = nullptr;
    QLabel* m_statusValue = nullptr;

    // Installation group (flat QGroupBox)
    QFormLayout* m_installForm = nullptr;
    ElidedPathLabel* m_locationValue = nullptr;
    QLabel* m_launcherKey = nullptr;
    ElidedPathLabel* m_launcherValue = nullptr;
    QLabel* m_iconKey = nullptr;
    ElidedPathLabel* m_iconValue = nullptr;
    QLabel* m_depsKey = nullptr;
    ElidedPathLabel* m_depsValue = nullptr;
    QLabel* m_compatKey = nullptr;
    QLabel* m_compatValue = nullptr;
    QLabel* m_compatHintLabel = nullptr;
    QLabel* m_repoValue = nullptr;

    // Collapsible Build & Technical Details
    CollapsibleSection* m_techSection = nullptr;
    QFormLayout* m_techForm = nullptr;
    ElidedPathLabel* m_techAssetValue = nullptr;
    ElidedPathLabel* m_techShaValue = nullptr;
    QLabel* m_techInstalledAtValue = nullptr;
    QLabel* m_techElfKey = nullptr;
    QLabel* m_techElfValue = nullptr;
    QLabel* m_techVdfKeyLabel = nullptr;
    QLabel* m_techVdfKeyValue = nullptr;
    QLabel* m_techProtonVerLabel = nullptr;
    QLabel* m_techProtonVerValue = nullptr;
    QLabel* m_techVdfStatusLabel = nullptr;
    QLabel* m_techVdfStatusValue = nullptr;
};

} // namespace tu
