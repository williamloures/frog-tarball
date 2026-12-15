#pragma once

#include "core/AppManager.h"
#include "gui/AppCardWidget.h"

#include <QAction>
#include <QCloseEvent>
#include <QFrame>
#include <QHash>
#include <QLabel>
#include <QMainWindow>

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
    void onInstallStable(const QString& appId);
    void onInstallPreRelease(const QString& appId);
    void onUpdateApp(const QString& appId);
    void onMoveToPreRelease(const QString& appId);
    void onMoveToStable(const QString& appId);
    void onUninstallApp(const QString& appId);
    void onCleanApp(const QString& appId);
    void onUpdateAll();
    void onOpenSettings();
    void onInstallSelfNow();

private:
    void updateToolbarState();
    void updateSelfIntegrationBanner();
    bool hasActiveOperations() const;

    AppManager* m_manager = nullptr;
    QHash<QString, AppCardWidget*> m_cards;
    QAction* m_refreshAction = nullptr;
    QAction* m_updateAllAction = nullptr;
    QAction* m_settingsAction = nullptr;
    QFrame* m_selfBanner = nullptr;
    QLabel* m_selfBannerLabel = nullptr;
    bool m_selfBannerDismissed = false;
};

} // namespace tu
