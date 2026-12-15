#pragma once

#include "core/AppManager.h"

#include <QFrame>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>

namespace tu {

class AppCardWidget : public QFrame {
    Q_OBJECT
public:
    explicit AppCardWidget(const AppSpec& spec, const AppManager* manager, QWidget* parent = nullptr);

    QString appId() const { return m_spec.id; }
    void updateState(const AppState& state);
    void refreshIcon();

signals:
    void installStableRequested(const QString& appId);
    void installPreReleaseRequested(const QString& appId);
    void updateRequested(const QString& appId);
    void moveToPreReleaseRequested(const QString& appId);
    void moveToStableRequested(const QString& appId);
    void uninstallRequested(const QString& appId);
    void cleanRequested(const QString& appId);
    void cancelRequested(const QString& appId);
    void openReleasesRequested(const QString& url);

private:
    AppSpec m_spec;
    const AppManager* m_manager = nullptr;
    QString m_releasesUrl;

    QLabel* m_iconLabel = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_channelBadge = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QLabel* m_installedValue = nullptr;
    QLabel* m_stableValue = nullptr;
    QLabel* m_preValue = nullptr;
    QLabel* m_statusValue = nullptr;

    QWidget* m_progressRow = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QLabel* m_progressLabel = nullptr;
    QPushButton* m_cancelBtn = nullptr;

    QPushButton* m_installStableBtn = nullptr;
    QPushButton* m_installPreBtn = nullptr;
    QPushButton* m_updateBtn = nullptr;
    QPushButton* m_moveToPreBtn = nullptr;
    QPushButton* m_moveToStableBtn = nullptr;
    QPushButton* m_uninstallBtn = nullptr;
    QPushButton* m_cleanBtn = nullptr;
    QPushButton* m_releasesBtn = nullptr;
};

} // namespace tu
