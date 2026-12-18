#pragma once

#include "core/AppManager.h"
#include "gui/AppDetailWidget.h"
#include "gui/AppListDelegate.h"
#include "gui/GuiWidgets.h"

#include <QAction>
#include <QCloseEvent>
#include <QHash>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QSplitter>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidgetItem>

namespace tu {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(AppManager* manager, QWidget* parent = nullptr);

signals:
    void aboutToRelaunch();

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void onAppStateChanged(const QString& appId);
    void onOperationProgressChanged(const QString& appId, int progressPercent, const QString& status);
    void onIconCached(const QString& appId);
    void onAllChecksFinished();
    void onOperationFinished(const QString& appId, bool success, const QString& message);
    void onManualDepCheckFinished(const QString& appId, bool ok, const QString& summary);
    void onSelfUpdateCompleted(const QString& newBinaryPath, const QString& newVersion);
    void onLogMessage(const QString& appId, const QString& message);
    void onCurrentItemChanged(QTreeWidgetItem* current, QTreeWidgetItem* previous);
    void onListContextMenu(const QPoint& pos);

    void onInstallStable(const QString& appId);
    void onInstallPreRelease(const QString& appId);
    void onUpdateApp(const QString& appId);
    void onLaunchApp(const QString& appId);
    void onMoveToPreRelease(const QString& appId);
    void onMoveToStable(const QString& appId);
    void onRecreateIntegration(const QString& appId);
    void onRepairCompatVdf(const QString& appId);
    void onRecreateAllIntegrations();
    void onRepairOutdatedLaunchers();
    void onCheckDependencies(const QString& appId);
    void onOpenInstallFolder(const QString& appId);
    void onCheckApp(const QString& appId);
    void onUninstallApp(const QString& appId);
    void onCleanApp(const QString& appId);
    void onUpdateAll();
    void onCancelAll();
    void onOpenSettings();
    void onInstallSelfNow();
    void onRelaunchInstalledSelf();
    void onRestartForSelfUpdate();
    void onShowAbout();

private:
    void populateAppList();
    void updateListItem(const QString& appId);
    void updateToolbarState();
    void updateSelfIntegrationBanner();
    void updateSelfRestartBanner();
    void updateLauncherNoticeBanner();
    void updateBannerBoxVisibility();
    void updateBusyAnimationTimer();
    void setActivityLogVisible(bool visible);
    void updateLogToggleLabel();
    void openUrlSafe(const QUrl& url, const QString& description);
    void loadUiSettings();
    void saveUiSettings();
    bool hasActiveOperations() const;
    int activeOperationCount() const;

    AppManager* m_manager = nullptr;
    AppListTree* m_appTree = nullptr;
    AppListDelegate* m_delegate = nullptr;
    QHash<QString, QTreeWidgetItem*> m_items;
    AppDetailWidget* m_detailWidget = nullptr;

    QSplitter* m_horizontalSplitter = nullptr;
    QSplitter* m_verticalSplitter = nullptr;

    QAction* m_refreshAction = nullptr;
    QAction* m_updateAllAction = nullptr;
    QAction* m_cancelAllAction = nullptr;
    QAction* m_recreateAllAct = nullptr;
    QAction* m_settingsAction = nullptr;

    QWidget* m_bannerBox = nullptr;
    InlineBanner* m_sandboxBanner = nullptr;

    InlineBanner* m_selfBanner = nullptr;
    QPushButton* m_selfInstallBtn = nullptr;
    QPushButton* m_selfRelaunchBtn = nullptr;
    bool m_selfBannerDismissed = false;

    InlineBanner* m_selfRestartBanner = nullptr;
    QPushButton* m_selfRestartBtn = nullptr;
    QString m_pendingRestartBinPath;
    QString m_pendingRestartVersion;

    InlineBanner* m_launcherNoticeBanner = nullptr;
    QPushButton* m_launcherNoticeBtn = nullptr;
    bool m_launcherBannerDismissed = false;

    QWidget* m_logContainer = nullptr;
    QPlainTextEdit* m_logView = nullptr;
    QToolButton* m_logToggleBtn = nullptr;
    QProgressBar* m_statusBusyBar = nullptr;
    int m_unreadLogWarnings = 0;
    int m_lastOpenLogHeight = 150;

    QTimer* m_busyAnimTimer = nullptr;
    qreal m_busyAnimPhase = 0.0;

    QSet<QString> m_batchUpdateIds;
    int m_batchUpdateFailures = 0;
    QSet<QString> m_batchRepairIds;
    int m_batchRepairSucceeded = 0;
    int m_batchRepairFailed = 0;
    bool m_quitAfterSelfRemoval = false;
};

} // namespace tu
