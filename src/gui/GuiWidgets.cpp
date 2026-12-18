#include "gui/GuiWidgets.h"

#include "core/DesktopIntegration.h"
#include "gui/AppListDelegate.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QEvent>
#include <QFile>
#include <QFontMetrics>
#include <QHash>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <cmath>

namespace tu {

namespace {

QHash<QString, QIcon>& iconCache() {
    static QHash<QString, QIcon> cache;
    return cache;
}

} // namespace

namespace GuiTheme {

bool isDarkPalette(const QPalette& pal) {
    // Qt 6.4-safe: avoid Qt 6.5's QStyleHints::colorScheme().
    return pal.color(QPalette::Window).lightness() < 128;
}

QColor blendColors(const QColor& fg, const QColor& bg, qreal alpha) {
    const qreal a = qBound<qreal>(0.0, alpha, 1.0);
    const int r = qRound(fg.red() * a + bg.red() * (1.0 - a));
    const int g = qRound(fg.green() * a + bg.green() * (1.0 - a));
    const int b = qRound(fg.blue() * a + bg.blue() * (1.0 - a));
    return QColor(r, g, b);
}

QColor mutedForeground(const QPalette& pal,
                       QPalette::ColorRole fgRole,
                       QPalette::ColorRole bgRole) {
    // Keep >= 4.5:1 readability across Breeze Light, Dark, and custom themes
    // instead of relying on low-contrast QPalette::PlaceholderText.
    return blendColors(pal.color(fgRole), pal.color(bgRole), 0.74);
}

QColor badgeBackground(BadgeTone tone, const QPalette& pal) {
    const bool dark = isDarkPalette(pal);
    switch (tone) {
    case BadgeTone::Neutral:
        return dark ? QColor(QStringLiteral("#4b5563")) : QColor(QStringLiteral("#555b66"));
    case BadgeTone::Info:
        return QColor(QStringLiteral("#2563eb"));
    case BadgeTone::Success:
        return QColor(QStringLiteral("#2a7b4f"));
    case BadgeTone::Warning:
        return QColor(QStringLiteral("#b45309"));
    case BadgeTone::Error:
        return QColor(QStringLiteral("#b91c1c"));
    case BadgeTone::PreRelease:
        return QColor(QStringLiteral("#7b2cbf"));
    }
    return pal.color(QPalette::Mid);
}

QColor badgeForeground(BadgeTone tone, const QPalette& pal) {
    Q_UNUSED(tone);
    Q_UNUSED(pal);
    return QColor(Qt::white);
}

QColor bannerAccent(BannerSeverity severity, const QPalette& pal) {
    switch (severity) {
    case BannerSeverity::Info: {
        const QColor hl = pal.color(QPalette::Highlight);
        return hl.isValid() ? hl : QColor(QStringLiteral("#3daee9"));
    }
    case BannerSeverity::Warning:
        return QColor(QStringLiteral("#f67400"));
    case BannerSeverity::Error:
        return QColor(QStringLiteral("#da4453"));
    }
    return QColor(QStringLiteral("#3daee9"));
}

QFont scaleFont(const QFont& base, qreal deltaPt) {
    QFont f = base;
    if (f.pointSizeF() > 0.0) {
        f.setPointSizeF(qMax<qreal>(6.0, f.pointSizeF() + deltaPt));
    } else if (f.pixelSize() > 0) {
        const int deltaPx = qRound(deltaPt * 1.33);
        f.setPixelSize(qMax(8, f.pixelSize() + deltaPx));
    }
    return f;
}

QIcon themedIcon(const QString& primary, const QString& fallback) {
    QIcon icon = QIcon::fromTheme(primary);
    if (icon.isNull() && !fallback.isEmpty()) {
        icon = QIcon::fromTheme(fallback);
    }
    return icon;
}

QIcon severityIcon(BannerSeverity severity, const QStyle* style) {
    const QStyle* st = style ? style : QApplication::style();
    QIcon icon;
    QStyle::StandardPixmap sp = QStyle::SP_MessageBoxInformation;
    switch (severity) {
    case BannerSeverity::Info:
        icon = QIcon::fromTheme(QStringLiteral("dialog-information"));
        sp = QStyle::SP_MessageBoxInformation;
        break;
    case BannerSeverity::Warning:
        icon = QIcon::fromTheme(QStringLiteral("dialog-warning"));
        sp = QStyle::SP_MessageBoxWarning;
        break;
    case BannerSeverity::Error:
        icon = QIcon::fromTheme(QStringLiteral("dialog-error"));
        sp = QStyle::SP_MessageBoxCritical;
        break;
    }
    if (icon.isNull() && st) {
        icon = st->standardIcon(sp);
    }
    return icon;
}

QIcon resolveAppIcon(const AppSpec& spec, const AppManager* manager) {
    auto& cache = iconCache();
    const auto it = cache.constFind(spec.id);
    if (it != cache.constEnd()) {
        return it.value();
    }

    QIcon icon;
    if (!spec.desktop.embeddedIconPath.isEmpty()) {
        icon = QIcon(spec.desktop.embeddedIconPath);
    }
    if (icon.isNull() && manager && spec.kind == AppKind::DesktopApp && !spec.desktop.iconName.isEmpty()) {
        const QString expected = DesktopIntegration::expectedIconPath(spec, manager->paths());
        if (!expected.isEmpty() && QFile::exists(expected)) {
            icon = QIcon(expected);
        }
    }
    if (icon.isNull() && manager) {
        const QString cached = manager->cachedIconPathFor(spec.id);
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

    cache.insert(spec.id, icon);
    return icon;
}

void invalidateAppIconCache(const QString& appId) {
    if (appId.isEmpty()) {
        iconCache().clear();
    } else {
        iconCache().remove(appId);
    }
}

bool confirmAction(QWidget* parent,
                   QMessageBox::Icon icon,
                   const QString& title,
                   const QString& text,
                   const QString& confirmButtonText,
                   const QString& cancelButtonText,
                   bool defaultToCancel,
                   const QString& detailedText) {
    QMessageBox box(icon, title, text, QMessageBox::NoButton, parent);
    if (!detailedText.isEmpty()) {
        box.setDetailedText(detailedText);
    }
    const QMessageBox::ButtonRole confirmRole =
        defaultToCancel ? QMessageBox::DestructiveRole : QMessageBox::AcceptRole;
    QPushButton* confirmBtn = box.addButton(confirmButtonText, confirmRole);
    QPushButton* cancelBtn = box.addButton(cancelButtonText, QMessageBox::RejectRole);
    box.setEscapeButton(cancelBtn);
    box.setDefaultButton(defaultToCancel ? cancelBtn : confirmBtn);
    box.exec();
    return box.clickedButton() == confirmBtn;
}

} // namespace GuiTheme

// --- IconWidget -------------------------------------------------------------

IconWidget::IconWidget(int logicalSize, QWidget* parent)
    : QWidget(parent), m_size(logicalSize) {
    setFixedSize(logicalSize, logicalSize);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void IconWidget::setIcon(const QIcon& icon, bool roundedClip) {
    m_icon = icon;
    m_roundedClip = roundedClip;
    update();
}

QSize IconWidget::sizeHint() const {
    return QSize(m_size, m_size);
}

void IconWidget::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    if (m_icon.isNull()) {
        return;
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (m_roundedClip) {
        QPainterPath clip;
        const qreal radius = qMax<qreal>(4.0, m_size * 0.14);
        clip.addRoundedRect(QRectF(rect()), radius, radius);
        p.setClipPath(clip);
    }
    m_icon.paint(&p, rect(), Qt::AlignCenter);
}

// --- StatusBadge ------------------------------------------------------------

StatusBadge::StatusBadge(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QFont StatusBadge::badgeFont() const {
    QFont f = GuiTheme::scaleFont(font(), -1.5);
    f.setBold(true);
    return f;
}

void StatusBadge::setBadge(const QString& text, BadgeTone tone) {
    if (m_text == text && m_tone == tone) {
        return;
    }
    m_text = text;
    m_tone = tone;
    setAccessibleName(text);
    updateGeometry();
    update();
}

QSize StatusBadge::sizeHint() const {
    if (m_text.isEmpty()) {
        return QSize(0, 0);
    }
    const QFontMetrics fm(badgeFont());
    return QSize(fm.horizontalAdvance(m_text) + 16, fm.height() + 6);
}

void StatusBadge::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    if (m_text.isEmpty()) {
        return;
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor bg = GuiTheme::badgeBackground(m_tone, palette());
    const QColor fg = GuiTheme::badgeForeground(m_tone, palette());
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4.0, 4.0);
    p.setFont(badgeFont());
    p.setPen(fg);
    p.drawText(rect(), Qt::AlignCenter, m_text);
}

void StatusBadge::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange ||
        event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        updateGeometry();
        update();
    }
}

// --- InlineBanner -----------------------------------------------------------

InlineBanner::InlineBanner(BannerSeverity severity, QWidget* parent)
    : QFrame(parent), m_severity(severity) {
    setFrameShape(QFrame::NoFrame);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(10, 7, 10, 7);
    row->setSpacing(10);

    m_iconWidget = new IconWidget(22, this);
    row->addWidget(m_iconWidget, 0, Qt::AlignVCenter);

    m_label = new QLabel(this);
    m_label->setWordWrap(true);
    m_label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_label->setMinimumWidth(0);
    m_label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    row->addWidget(m_label, 1);

    m_buttonLayout = new QHBoxLayout();
    m_buttonLayout->setContentsMargins(0, 0, 0, 0);
    m_buttonLayout->setSpacing(6);
    row->addLayout(m_buttonLayout, 0);

    refreshIconAndAccessibility();
}

void InlineBanner::setSeverity(BannerSeverity severity) {
    if (m_severity == severity) {
        return;
    }
    m_severity = severity;
    refreshIconAndAccessibility();
    update();
}

void InlineBanner::setText(const QString& text) {
    m_label->setText(text);
    m_label->setAccessibleDescription(text);
    refreshIconAndAccessibility();
}

QString InlineBanner::text() const {
    return m_label->text();
}

QPushButton* InlineBanner::addActionButton(const QString& text, const QIcon& icon) {
    auto* btn = new QPushButton(text, this);
    if (!icon.isNull()) {
        btn->setIcon(icon);
    }
    m_buttonLayout->addWidget(btn);
    return btn;
}

void InlineBanner::refreshIconAndAccessibility() {
    m_iconWidget->setIcon(GuiTheme::severityIcon(m_severity, style()));
    QString sevName;
    switch (m_severity) {
    case BannerSeverity::Info:
        sevName = QStringLiteral("Information");
        break;
    case BannerSeverity::Warning:
        sevName = QStringLiteral("Warning");
        break;
    case BannerSeverity::Error:
        sevName = QStringLiteral("Error");
        break;
    }
    setAccessibleName(sevName);
    setAccessibleDescription(m_label->text());
    m_label->setAccessibleName(sevName);
}

void InlineBanner::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QColor windowBg = palette().color(QPalette::Window);
    const QColor accent = GuiTheme::bannerAccent(m_severity, palette());
    const qreal tintAlpha = GuiTheme::isDarkPalette(palette()) ? 0.18 : 0.14;
    const QColor fill = GuiTheme::blendColors(accent, windowBg, tintAlpha);
    const QColor border = GuiTheme::blendColors(accent, windowBg, 0.72);

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setBrush(fill);
    p.setPen(QPen(border, 1.0));
    p.drawRoundedRect(r, 4.0, 4.0);
}

void InlineBanner::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange ||
        event->type() == QEvent::StyleChange) {
        refreshIconAndAccessibility();
        update();
    }
}

// --- ElidedLabel ------------------------------------------------------------

ElidedLabel::ElidedLabel(QWidget* parent) : QLabel(parent) {
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    setMinimumWidth(0);
}

void ElidedLabel::setFullText(const QString& text, Qt::TextElideMode mode) {
    m_fullText = text;
    m_elideMode = mode;
    setToolTip(text);
    setAccessibleName(text);
    setAccessibleDescription(text);
    updateElided();
}

void ElidedLabel::resizeEvent(QResizeEvent* event) {
    QLabel::resizeEvent(event);
    updateElided();
}

void ElidedLabel::changeEvent(QEvent* event) {
    QLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        updateElided();
    }
}

void ElidedLabel::updateElided() {
    const int avail = qMax(24, contentsRect().width());
    QLabel::setText(fontMetrics().elidedText(m_fullText, m_elideMode, avail));
}

// --- ElidedPathLabel --------------------------------------------------------

ElidedPathLabel::ElidedPathLabel(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setMinimumWidth(0);
    setFocusPolicy(Qt::StrongFocus);

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);

    m_iconWidget = new IconWidget(16, this);
    m_iconWidget->setVisible(false);
    row->addWidget(m_iconWidget, 0, Qt::AlignVCenter);

    m_textLabel = new QLabel(QStringLiteral("—"), this);
    m_textLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_textLabel->setMinimumWidth(0);
    row->addWidget(m_textLabel, 1, Qt::AlignVCenter);
}

void ElidedPathLabel::setPathInfo(const QString& statusPrefix,
                                  const QString& fullPath,
                                  const QIcon& statusIcon,
                                  const QString& copyValueOverride) {
    m_prefix = statusPrefix;
    m_fullPath = fullPath;
    m_copyValue = copyValueOverride.isEmpty() ? fullPath : copyValueOverride;

    m_iconWidget->setVisible(!statusIcon.isNull());
    m_iconWidget->setIcon(statusIcon);

    const QString fullCombined = m_prefix.isEmpty()
                                     ? m_fullPath
                                     : (m_fullPath.isEmpty() ? m_prefix : m_prefix + m_fullPath);
    setToolTip(fullCombined);
    m_textLabel->setToolTip(fullCombined);
    setAccessibleName(fullCombined);
    setAccessibleDescription(m_copyValue.isEmpty() ? fullCombined : m_copyValue);
    updateDisplay();
}

void ElidedPathLabel::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updateDisplay();
}

void ElidedPathLabel::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        updateDisplay();
    }
}

void ElidedPathLabel::keyPressEvent(QKeyEvent* event) {
    if (event->matches(QKeySequence::Copy)) {
        copyToClipboard();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void ElidedPathLabel::contextMenuEvent(QContextMenuEvent* event) {
    if (m_copyValue.isEmpty() && m_prefix.isEmpty()) {
        return;
    }
    QMenu menu(this);
    if (!m_copyValue.isEmpty()) {
        menu.addAction(GuiTheme::themedIcon(QStringLiteral("edit-copy")),
                       QStringLiteral("Copy Path"),
                       this, &ElidedPathLabel::copyToClipboard);
    }
    const QString combined = m_prefix + m_fullPath;
    if (!m_prefix.isEmpty() && combined != m_copyValue) {
        menu.addAction(QStringLiteral("Copy Full Text"), this, [combined]() {
            if (QClipboard* cb = QApplication::clipboard()) {
                cb->setText(combined);
            }
        });
    }
    menu.exec(event->globalPos());
}

void ElidedPathLabel::copyToClipboard() {
    const QString toCopy = m_copyValue.isEmpty() ? (m_prefix + m_fullPath) : m_copyValue;
    if (!toCopy.isEmpty()) {
        if (QClipboard* cb = QApplication::clipboard()) {
            cb->setText(toCopy);
        }
    }
}

void ElidedPathLabel::updateDisplay() {
    const QFontMetrics fm = m_textLabel->fontMetrics();
    const int avail = qMax(40, m_textLabel->contentsRect().width());
    if (m_fullPath.isEmpty()) {
        m_textLabel->setText(fm.elidedText(m_prefix, Qt::ElideRight, avail));
        return;
    }
    const int prefixW = fm.horizontalAdvance(m_prefix);
    const int pathAvail = avail - prefixW;
    if (pathAvail <= 28) {
        m_textLabel->setText(fm.elidedText(m_prefix + m_fullPath, Qt::ElideMiddle, avail));
        return;
    }
    const QString elidedPath = fm.elidedText(m_fullPath, Qt::ElideMiddle, pathAvail);
    m_textLabel->setText(m_prefix + elidedPath);
}

// --- CollapsibleSection -----------------------------------------------------

CollapsibleSection::CollapsibleSection(const QString& title, QWidget* parent) : QWidget(parent) {
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(6);

    m_toggleBtn = new QToolButton(this);
    m_toggleBtn->setText(title);
    m_toggleBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_toggleBtn->setArrowType(Qt::RightArrow);
    m_toggleBtn->setCheckable(true);
    m_toggleBtn->setChecked(false);
    m_toggleBtn->setAutoRaise(true);
    QFont f = m_toggleBtn->font();
    f.setBold(true);
    m_toggleBtn->setFont(f);
    m_toggleBtn->setAccessibleName(title);

    connect(m_toggleBtn, &QToolButton::toggled, this, [this](bool on) {
        m_toggleBtn->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
        if (m_content) {
            m_content->setVisible(on);
        }
        emit toggled(on);
    });

    m_layout->addWidget(m_toggleBtn, 0, Qt::AlignLeft);
}

void CollapsibleSection::setContentWidget(QWidget* content) {
    if (m_content) {
        m_layout->removeWidget(m_content);
        m_content->deleteLater();
    }
    m_content = content;
    if (m_content) {
        m_content->setParent(this);
        m_content->setVisible(m_toggleBtn->isChecked());
        m_layout->addWidget(m_content);
    }
}

void CollapsibleSection::setExpanded(bool expanded) {
    m_toggleBtn->setChecked(expanded);
}

bool CollapsibleSection::isExpanded() const {
    return m_toggleBtn->isChecked();
}

// --- AppListTree ------------------------------------------------------------

AppListTree::AppListTree(QWidget* parent) : QTreeWidget(parent) {}

bool AppListTree::isSectionIndex(const QModelIndex& idx) const {
    return idx.isValid() && idx.data(RoleIsSection).toBool();
}

QModelIndex AppListTree::firstSelectableIndex() const {
    for (int i = 0; i < topLevelItemCount(); ++i) {
        QTreeWidgetItem* sec = topLevelItem(i);
        if (sec->childCount() > 0) {
            return indexFromItem(sec->child(0), 0);
        }
    }
    return {};
}

QModelIndex AppListTree::lastSelectableIndex() const {
    for (int i = topLevelItemCount() - 1; i >= 0; --i) {
        QTreeWidgetItem* sec = topLevelItem(i);
        if (sec->childCount() > 0) {
            return indexFromItem(sec->child(sec->childCount() - 1), 0);
        }
    }
    return {};
}

QModelIndex AppListTree::nextSelectableIndex(const QModelIndex& from, int step) const {
    QVector<QModelIndex> flat;
    for (int i = 0; i < topLevelItemCount(); ++i) {
        QTreeWidgetItem* sec = topLevelItem(i);
        for (int j = 0; j < sec->childCount(); ++j) {
            flat.push_back(indexFromItem(sec->child(j), 0));
        }
    }
    if (flat.isEmpty()) {
        return {};
    }
    const int curPos = flat.indexOf(from);
    if (curPos < 0) {
        return step >= 0 ? flat.first() : flat.last();
    }
    const int nextPos = qBound(0, curPos + step, flat.size() - 1);
    return flat.at(nextPos);
}

QModelIndex AppListTree::moveCursor(CursorAction cursorAction, Qt::KeyboardModifiers modifiers) {
    switch (cursorAction) {
    case MoveUp:
        return nextSelectableIndex(currentIndex(), -1);
    case MoveDown:
        return nextSelectableIndex(currentIndex(), 1);
    case MoveHome:
        return firstSelectableIndex();
    case MoveEnd:
        return lastSelectableIndex();
    case MovePageUp:
        return nextSelectableIndex(currentIndex(), -4);
    case MovePageDown:
        return nextSelectableIndex(currentIndex(), 4);
    default:
        break;
    }
    const QModelIndex candidate = QTreeWidget::moveCursor(cursorAction, modifiers);
    if (isSectionIndex(candidate)) {
        return currentIndex();
    }
    return candidate;
}

void AppListTree::mousePressEvent(QMouseEvent* event) {
    const QModelIndex idx = indexAt(event->pos());
    if (isSectionIndex(idx)) {
        event->accept();
        return;
    }
    QTreeWidget::mousePressEvent(event);
}

void AppListTree::mouseDoubleClickEvent(QMouseEvent* event) {
    const QModelIndex idx = indexAt(event->pos());
    if (isSectionIndex(idx)) {
        event->accept();
        return;
    }
    QTreeWidget::mouseDoubleClickEvent(event);
}

} // namespace tu
