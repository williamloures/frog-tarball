#include "gui/AppCardWidget.h"

#include <QFile>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QVBoxLayout>

namespace tu {

namespace {

QString formatReleaseCell(const std::optional<ReleaseInfo>& rel) {
    if (!rel.has_value()) {
        return QStringLiteral("—");
    }
    if (rel->ageStr.isEmpty()) {
        return QStringLiteral("%1 (%2)").arg(rel->tag, rel->dateStr);
    }
    return QStringLiteral("%1  (%2, %3)").arg(rel->tag, rel->dateStr, rel->ageStr);
}

void styleBadge(QLabel* label, const QString& text, const QString& bgHex, const QString& fgHex) {
    label->setText(text);
    label->setStyleSheet(QStringLiteral(
        "QLabel { background-color: %1; color: %2; border-radius: 4px; "
        "padding: 2px 8px; font-weight: 600; font-size: 11px; }")
                             .arg(bgHex, fgHex));
}

} // namespace

AppCardWidget::AppCardWidget(const AppSpec& spec, const AppManager* manager, QWidget* parent)
    : QFrame(parent), m_spec(spec), m_manager(manager) {
    m_releasesUrl = QStringLiteral("https://github.com/%1/releases").arg(spec.githubRepo);

    setFrameShape(QFrame::StyledPanel);
    setFrameShadow(QFrame::Raised);
    setObjectName(QStringLiteral("AppCardWidget"));

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(14, 12, 14, 12);
    rootLayout->setSpacing(10);

    // Header row: official icon + title + badge + releases link
    auto* headerLayout = new QHBoxLayout();
    headerLayout->setSpacing(12);

    m_iconLabel = new QLabel(this);
    m_iconLabel->setFixedSize(44, 44);
    m_iconLabel->setAlignment(Qt::AlignCenter);
    headerLayout->addWidget(m_iconLabel);

    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(2);

    auto* titleTop = new QHBoxLayout();
    titleTop->setSpacing(8);
    m_titleLabel = new QLabel(spec.displayName, this);
    QFont titleFont = m_titleLabel->font();
    titleFont.setPointSize(titleFont.pointSize() + 2);
    titleFont.setBold(true);
    m_titleLabel->setFont(titleFont);
    titleTop->addWidget(m_titleLabel);

    m_channelBadge = new QLabel(this);
    titleTop->addWidget(m_channelBadge);
    titleTop->addStretch();
    titleCol->addLayout(titleTop);

    m_summaryLabel = new QLabel(spec.summary, this);
    m_summaryLabel->setWordWrap(true);
    QPalette dimPal = m_summaryLabel->palette();
    dimPal.setColor(QPalette::WindowText, dimPal.color(QPalette::PlaceholderText));
    m_summaryLabel->setPalette(dimPal);
    titleCol->addWidget(m_summaryLabel);

    headerLayout->addLayout(titleCol, 1);

    m_releasesBtn = new QPushButton(QStringLiteral("Releases"), this);
    m_releasesBtn->setIcon(QIcon::fromTheme(QStringLiteral("internet-web-browser")));
    m_releasesBtn->setToolTip(QStringLiteral("Open %1 releases on GitHub").arg(spec.displayName));
    connect(m_releasesBtn, &QPushButton::clicked, this,
            [this]() { emit openReleasesRequested(m_releasesUrl); });
    headerLayout->addWidget(m_releasesBtn, 0, Qt::AlignTop);

    rootLayout->addLayout(headerLayout);

    // Version info grid
    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(4);

    auto makeKey = [this](const QString& text) {
        auto* lbl = new QLabel(text, this);
        QFont f = lbl->font();
        f.setBold(true);
        lbl->setFont(f);
        return lbl;
    };

    m_installedValue = new QLabel(QStringLiteral("—"), this);
    m_stableValue = new QLabel(QStringLiteral("Checking..."), this);
    m_preValue = new QLabel(spec.trackPreReleases ? QStringLiteral("Checking...") : QStringLiteral("N/A"), this);
    m_statusValue = new QLabel(QStringLiteral("Checking..."), this);
    m_installedValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_stableValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_preValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_statusValue->setWordWrap(true);

    grid->addWidget(makeKey(QStringLiteral("Installed:")), 0, 0);
    grid->addWidget(m_installedValue, 0, 1);
    grid->addWidget(makeKey(QStringLiteral("Status:")), 0, 2);
    grid->addWidget(m_statusValue, 0, 3);

    grid->addWidget(makeKey(QStringLiteral("Latest Stable:")), 1, 0);
    grid->addWidget(m_stableValue, 1, 1);
    grid->addWidget(makeKey(QStringLiteral("Latest Pre-release:")), 1, 2);
    grid->addWidget(m_preValue, 1, 3);

    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);
    rootLayout->addLayout(grid);

    // Progress row (hidden unless busy)
    m_progressRow = new QWidget(this);
    auto* progLayout = new QHBoxLayout(m_progressRow);
    progLayout->setContentsMargins(0, 2, 0, 2);
    progLayout->setSpacing(8);

    m_progressBar = new QProgressBar(m_progressRow);
    m_progressBar->setMinimumWidth(180);
    m_progressBar->setMaximumHeight(18);
    progLayout->addWidget(m_progressBar, 1);

    m_progressLabel = new QLabel(m_progressRow);
    progLayout->addWidget(m_progressLabel, 1);

    m_cancelBtn = new QPushButton(QStringLiteral("Cancel"), m_progressRow);
    m_cancelBtn->setIcon(QIcon::fromTheme(QStringLiteral("process-stop")));
    connect(m_cancelBtn, &QPushButton::clicked, this,
            [this]() { emit cancelRequested(m_spec.id); });
    progLayout->addWidget(m_cancelBtn);

    m_progressRow->setVisible(false);
    rootLayout->addWidget(m_progressRow);

    // Action buttons row
    auto* btnLayout = new QHBoxLayout();
    btnLayout->setSpacing(6);

    m_installStableBtn = new QPushButton(QStringLiteral("Install"), this);
    m_installStableBtn->setIcon(QIcon::fromTheme(QStringLiteral("download")));
    connect(m_installStableBtn, &QPushButton::clicked, this,
            [this]() { emit installStableRequested(m_spec.id); });

    m_installPreBtn = new QPushButton(QStringLiteral("Install Pre-release"), this);
    m_installPreBtn->setIcon(QIcon::fromTheme(QStringLiteral("applications-development")));
    connect(m_installPreBtn, &QPushButton::clicked, this,
            [this]() { emit installPreReleaseRequested(m_spec.id); });

    m_updateBtn = new QPushButton(QStringLiteral("Update"), this);
    m_updateBtn->setIcon(QIcon::fromTheme(QStringLiteral("system-software-update")));
    connect(m_updateBtn, &QPushButton::clicked, this,
            [this]() { emit updateRequested(m_spec.id); });

    m_moveToPreBtn = new QPushButton(QStringLiteral("Move to Pre-release"), this);
    m_moveToPreBtn->setIcon(QIcon::fromTheme(QStringLiteral("go-next")));
    connect(m_moveToPreBtn, &QPushButton::clicked, this,
            [this]() { emit moveToPreReleaseRequested(m_spec.id); });

    m_moveToStableBtn = new QPushButton(QStringLiteral("Move to Stable"), this);
    m_moveToStableBtn->setIcon(QIcon::fromTheme(QStringLiteral("go-previous")));
    connect(m_moveToStableBtn, &QPushButton::clicked, this,
            [this]() { emit moveToStableRequested(m_spec.id); });

    m_uninstallBtn = new QPushButton(QStringLiteral("Uninstall"), this);
    m_uninstallBtn->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
    m_uninstallBtn->setToolTip(QStringLiteral("Remove installation only (keeps user configuration)"));
    connect(m_uninstallBtn, &QPushButton::clicked, this,
            [this]() { emit uninstallRequested(m_spec.id); });

    m_cleanBtn = new QPushButton(QStringLiteral("Clean"), this);
    m_cleanBtn->setIcon(QIcon::fromTheme(QStringLiteral("edit-clear-all")));
    m_cleanBtn->setToolTip(QStringLiteral("Remove installation, configs, cache, .desktop entry, and icon"));
    connect(m_cleanBtn, &QPushButton::clicked, this,
            [this]() { emit cleanRequested(m_spec.id); });

    btnLayout->addWidget(m_installStableBtn);
    btnLayout->addWidget(m_installPreBtn);
    btnLayout->addWidget(m_updateBtn);
    btnLayout->addWidget(m_moveToPreBtn);
    btnLayout->addWidget(m_moveToStableBtn);
    btnLayout->addStretch();
    btnLayout->addWidget(m_uninstallBtn);
    btnLayout->addWidget(m_cleanBtn);
    rootLayout->addLayout(btnLayout);

    refreshIcon();
}

void AppCardWidget::refreshIcon() {
    QIcon icon;

    // 1. Embedded official SVG (Frog Tarball)
    if (!m_spec.desktop.embeddedIconPath.isEmpty()) {
        icon = QIcon(m_spec.desktop.embeddedIconPath);
    }

    // 2. Installed scalable SVG icon
    if (icon.isNull() && m_manager && m_spec.kind == AppKind::DesktopApp && !m_spec.desktop.iconName.isEmpty()) {
        const QString installedSvg = m_manager->paths().scalableIconPath(m_spec.desktop.iconName);
        if (QFile::exists(installedSvg)) {
            icon = QIcon(installedSvg);
        }
    }

    // 3. Cached official project icon downloaded from the project's GitHub repo/org
    if (icon.isNull() && m_manager) {
        const QString cached = m_manager->cachedIconPathFor(m_spec.id);
        if (!cached.isEmpty() && QFile::exists(cached)) {
            icon = QIcon(cached);
        }
    }

    // 4. Fallback theme icon while official icon downloads
    if (icon.isNull() && !m_spec.desktop.iconName.isEmpty()) {
        icon = QIcon::fromTheme(m_spec.desktop.iconName);
    }
    if (icon.isNull()) {
        icon = QIcon::fromTheme(m_spec.kind == AppKind::SteamCompatTool
                                    ? QStringLiteral("applications-games")
                                    : QStringLiteral("application-x-executable"));
    }

    m_iconLabel->setPixmap(icon.pixmap(40, 40));
}

void AppCardWidget::updateState(const AppState& st) {
    refreshIcon();

    if (st.latestStable.has_value() && !st.latestStable->htmlUrl.isEmpty()) {
        m_releasesUrl = st.latestStable->htmlUrl;
    }

    // Channel badge
    if (!st.installed) {
        styleBadge(m_channelBadge, QStringLiteral("Not Installed"),
                   QStringLiteral("#555b66"), QStringLiteral("#f0f2f5"));
    } else if (st.installedIsPreRelease) {
        styleBadge(m_channelBadge, QStringLiteral("Pre-release"),
                   QStringLiteral("#7b2cbf"), QStringLiteral("#ffffff"));
    } else {
        styleBadge(m_channelBadge, QStringLiteral("Stable"),
                   QStringLiteral("#2a7b4f"), QStringLiteral("#ffffff"));
    }

    if (!st.installed) {
        m_installedValue->setText(QStringLiteral("—"));
        m_installedValue->setToolTip(QString());
    } else {
        const QString ver = st.installedVersion.isEmpty() ? QStringLiteral("Unknown") : st.installedVersion;
        const QString ch = st.installedIsPreRelease ? QStringLiteral("pre-release") : QStringLiteral("stable");
        m_installedValue->setText(QStringLiteral("%1 (%2)").arg(ver, ch));
        m_installedValue->setToolTip(QStringLiteral("Location: %1").arg(st.installPath));
    }

    if (st.checking) {
        m_stableValue->setText(QStringLiteral("Checking..."));
        m_preValue->setText(st.spec.trackPreReleases ? QStringLiteral("Checking...") : QStringLiteral("N/A"));
    } else if (st.fetchError) {
        m_stableValue->setText(QStringLiteral("Error"));
        m_preValue->setText(st.spec.trackPreReleases ? QStringLiteral("Error") : QStringLiteral("N/A"));
    } else {
        m_stableValue->setText(formatReleaseCell(st.latestStable));
        if (!st.spec.trackPreReleases) {
            m_preValue->setText(QStringLiteral("N/A"));
        } else {
            QString preText = formatReleaseCell(st.latestPreRelease);
            if (st.latestPreRelease.has_value() && st.preReleaseIsAheadOfStable()) {
                preText += QStringLiteral("  ★");
            }
            m_preValue->setText(preText);
        }
    }

    QString statusText = st.statusSummary();
    if (!st.busy && !st.lastError.isEmpty()) {
        statusText = QStringLiteral("Error: %1").arg(st.lastError);
    }
    m_statusValue->setText(statusText);

    m_progressRow->setVisible(st.busy);
    if (st.busy) {
        if (st.progressPercent < 0) {
            m_progressBar->setRange(0, 0);
        } else {
            m_progressBar->setRange(0, 100);
            m_progressBar->setValue(st.progressPercent);
        }
        m_progressLabel->setText(st.operationStatus);
    }

    m_installStableBtn->setEnabled(st.canInstallStable());
    m_installStableBtn->setToolTip(
        st.installed ? QStringLiteral("Already installed")
                     : QStringLiteral("Install latest stable release"));

    m_installPreBtn->setEnabled(st.canInstallPreRelease());
    if (!st.spec.trackPreReleases) {
        m_installPreBtn->setToolTip(QStringLiteral("No pre-release channel available"));
    } else if (st.installed) {
        m_installPreBtn->setToolTip(QStringLiteral("Already installed"));
    } else {
        m_installPreBtn->setToolTip(QStringLiteral("Install latest pre-release"));
    }

    const bool canUpd = !st.busy && !st.checking && st.hasUpdate();
    m_updateBtn->setEnabled(canUpd);
    if (const auto target = st.updateTarget(); target.has_value()) {
        m_updateBtn->setText(QStringLiteral("Update (%1)").arg(target->tag));
    } else {
        m_updateBtn->setText(QStringLiteral("Update"));
    }

    m_moveToPreBtn->setEnabled(st.canMoveToPreRelease());
    if (!st.spec.trackPreReleases) {
        m_moveToPreBtn->setToolTip(QStringLiteral("No pre-release channel available"));
    } else if (st.latestPreRelease.has_value()) {
        m_moveToPreBtn->setToolTip(
            QStringLiteral("Switch to pre-release %1").arg(st.latestPreRelease->tag));
    }

    m_moveToStableBtn->setEnabled(st.canMoveToStable());
    if (st.installedIsPreRelease && st.stableIsAheadOfInstalled() && st.latestStable.has_value()) {
        m_moveToStableBtn->setText(QStringLiteral("Move to Stable (%1)").arg(st.latestStable->tag));
    } else {
        m_moveToStableBtn->setText(QStringLiteral("Move to Stable"));
    }

    m_uninstallBtn->setEnabled(st.canUninstall());
    m_cleanBtn->setEnabled(st.canClean());
}

} // namespace tu
