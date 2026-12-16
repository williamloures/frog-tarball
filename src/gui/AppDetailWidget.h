#pragma once

#include "core/AppManager.h"

#include <QAction>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QLabel>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QToolButton>
#include <QWidget>

namespace tu {

class AppDetailWidget : public QWidget {
    Q_OBJECT
public:
    explicit AppDetailWidget(const AppManager* manager, QWidget* parent = nullptr);

    void setAppState(const AppState& state);
    void refreshIcon();
    QString currentAppId() const { return m_currentAppId; }
    int recommendedMinimumWidth() const;

signals:
    void installStableRequested(const QString& appId);
    void installPreReleaseRequested(const QString& appId);
    void updateRequested(const QString& appId);
    void moveToPreReleaseRequested(const QString& appId);
    void moveToStableRequested(const QString& appId);
    void recreateIntegrationRequested(const QString& appId);
    void checkDependenciesRequested(const QString& appId);
    void openInstallFolderRequested(const QString& appId);
    void checkAppRequested(const QString& appId);
    void uninstallRequested(const QString& appId);
    void cleanRequested(const QString& appId);
    void cancelRequested(const QString& appId);
    void openReleasesRequested(const QString& url);

private:
    QIcon resolveIcon(const AppSpec& spec) const;

    const AppManager* m_manager = nullptr;
    QString m_currentAppId;
    QString m_releasesUrl;

    // Header
    QLabel* m_iconLabel = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_channelBadge = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QPushButton* m_releasesBtn = nullptr;

    // Contextual action bar
    QWidget* m_actionBar = nullptr;
    QPushButton* m_installStableBtn = nullptr;
    QPushButton* m_installPreBtn = nullptr;
    QPushButton* m_updateBtn = nullptr;
    QPushButton* m_moveToStableBtn = nullptr;
    QPushButton* m_moveToPreBtn = nullptr;
    QPushButton* m_repairIntegrationBtn = nullptr;
    QToolButton* m_manageBtn = nullptr;
    QMenu* m_manageMenu = nullptr;
    QAction* m_recreateIntegrationAct = nullptr;
    QAction* m_checkDepsAct = nullptr;
    QAction* m_openFolderAct = nullptr;
    QAction* m_checkAppAct = nullptr;
    QAction* m_uninstallAct = nullptr;
    QAction* m_cleanAct = nullptr;

    // Busy progress row
    QWidget* m_progressRow = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QLabel* m_progressLabel = nullptr;
    QPushButton* m_cancelBtn = nullptr;

    // Inline error & advisory dependency warning notices
    QFrame* m_errorBanner = nullptr;
    QLabel* m_errorLabel = nullptr;
    QFrame* m_depWarningBanner = nullptr;
    QLabel* m_depWarningLabel = nullptr;

    // Releases group
    QFormLayout* m_releasesForm = nullptr;
    QLabel* m_installedValue = nullptr;
    QLabel* m_stableValue = nullptr;
    QLabel* m_preKeyLabel = nullptr;
    QLabel* m_preValue = nullptr;
    QLabel* m_statusValue = nullptr;

    // Installation & Integration group
    QFormLayout* m_installForm = nullptr;
    QLabel* m_locationValue = nullptr;
    QLabel* m_desktopEntryKey = nullptr;
    QLabel* m_desktopEntryValue = nullptr;
    QLabel* m_iconKey = nullptr;
    QLabel* m_iconValue = nullptr;
    QLabel* m_depsKey = nullptr;
    QLabel* m_depsValue = nullptr;
    QLabel* m_compatNoteKey = nullptr;
    QLabel* m_compatNoteValue = nullptr;
    QLabel* m_repoValue = nullptr;
};

} // namespace tu
