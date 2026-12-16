#pragma once

#include "core/AppManager.h"
#include "gui/AppDetailWidget.h"

#include <QAction>
#include <QCloseEvent>
#include <QFrame>
#include <QHash>
#include <QLabel>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QToolButton>
#include <QTreeWidget>

namespace tu {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(AppManager* manager, QWidget* parent = nullptr);

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void onAppStateChanged(const QString& appId);
    void onIconCached(const QString& appId);
    void onAllChecksFinished();
    void onOperationFinished(const QString& appId, bool success, const QString& message);
    void onSelfUpdateCompleted(const QString& newBinaryPath, const QString& newVersion);
    void onLogMessage(const QString& appId, const QString& message);
    void onCurrentItemChanged(QTreeWidgetItem* current, QTreeWidgetItem* previous);
    void onListContextMenu(const QPoint& pos);

    void onInstallStable(const QString& appId);
    void onInstallPreRelease(const QString& appId);
    void onUpdateApp(const QString& appId);
    void onMoveToPreRelease(const QString& appId);
    void onMoveToStable(const QString& appId);
    void onRecreateIntegration(const QString& appId);
    void onRecreateAllIntegrations();
    void onCheckDependencies(const QString& appId);
    void onOpenInstallFolder(const QString& appId);
    void onCheckApp(const QString& appId);
    void onUninstallApp(const QString& appId);
    void onCleanApp(const QString& appId);
    void onUpdateAll();
    void onOpenSettings();
    void onInstallSelfNow();

private:
    void populateAppList();
    void updateListItem(const QString& appId);
    QIcon resolveListIcon(const AppSpec& spec) const;
    void updateToolbarState();
    void updateSelfIntegrationBanner();
    bool hasActiveOperations() const;

    AppManager* m_manager = nullptr;
    QTreeWidget* m_appTree = nullptr;
    QHash<QString, QTreeWidgetItem*> m_items;
    AppDetailWidget* m_detailWidget = nullptr;

    QAction* m_refreshAction = nullptr;
    QAction* m_updateAllAction = nullptr;
    QAction* m_recreateAllAct = nullptr;
    QAction* m_settingsAction = nullptr;

    QFrame* m_selfBanner = nullptr;
    QLabel* m_selfBannerLabel = nullptr;
    bool m_selfBannerDismissed = false;

    QPlainTextEdit* m_logView = nullptr;
    QToolButton* m_logToggleBtn = nullptr;
};

} // namespace tu
