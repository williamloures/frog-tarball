#pragma once

#include "core/AppManager.h"

#include <QColor>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QStyle>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWidget>

namespace tu {

enum class BadgeTone {
    Neutral,
    Info,
    Success,
    Warning,
    Error,
    PreRelease,
};

enum class BannerSeverity {
    Info,
    Warning,
    Error,
};

namespace GuiTheme {

bool isDarkPalette(const QPalette& pal);
QColor blendColors(const QColor& fg, const QColor& bg, qreal alpha);
QColor mutedForeground(const QPalette& pal,
                       QPalette::ColorRole fgRole = QPalette::WindowText,
                       QPalette::ColorRole bgRole = QPalette::Window);
QColor badgeBackground(BadgeTone tone, const QPalette& pal);
QColor badgeForeground(BadgeTone tone, const QPalette& pal);
QColor bannerAccent(BannerSeverity severity, const QPalette& pal);
QFont scaleFont(const QFont& base, qreal deltaPt);

QIcon themedIcon(const QString& primary, const QString& fallback = QString());
QIcon severityIcon(BannerSeverity severity, const QStyle* style = nullptr);
QIcon resolveAppIcon(const AppSpec& spec, const AppManager* manager);
void invalidateAppIconCache(const QString& appId = QString());

bool confirmAction(QWidget* parent,
                   QMessageBox::Icon icon,
                   const QString& title,
                   const QString& text,
                   const QString& confirmButtonText,
                   const QString& cancelButtonText = QStringLiteral("Cancel"),
                   bool defaultToCancel = true,
                   const QString& detailedText = QString());

} // namespace GuiTheme

// Pure Qt 6.4 HiDPI icon widget: paints QIcon directly in paintEvent so Wayland
// fractional/multi-monitor DPR changes stay crisp without Qt 6.6's DevicePixelRatioChange.
class IconWidget : public QWidget {
    Q_OBJECT
public:
    explicit IconWidget(int logicalSize, QWidget* parent = nullptr);

    void setIcon(const QIcon& icon, bool roundedClip = false);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QIcon m_icon;
    int m_size = 48;
    bool m_roundedClip = false;
};

// Font-relative, palette-aware pill badge (no hardcoded 11px QSS).
class StatusBadge : public QWidget {
    Q_OBJECT
public:
    explicit StatusBadge(QWidget* parent = nullptr);

    void setBadge(const QString& text, BadgeTone tone);
    QString text() const { return m_text; }
    BadgeTone tone() const { return m_tone; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    QFont badgeFont() const;

    QString m_text;
    BadgeTone m_tone = BadgeTone::Neutral;
};

// Pure Qt 6.4 Kirigami/KMessageWidget-inspired inline banner that adapts live to
// Breeze Light, Breeze Dark, and High-Contrast color schemes.
class InlineBanner : public QFrame {
    Q_OBJECT
public:
    explicit InlineBanner(BannerSeverity severity, QWidget* parent = nullptr);

    void setSeverity(BannerSeverity severity);
    void setText(const QString& text);
    QString text() const;

    QPushButton* addActionButton(const QString& text, const QIcon& icon = QIcon());

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void refreshIconAndAccessibility();

    BannerSeverity m_severity = BannerSeverity::Info;
    IconWidget* m_iconWidget = nullptr;
    QLabel* m_label = nullptr;
    QHBoxLayout* m_buttonLayout = nullptr;
};

// Single-line middle-elided label preserving full text in tooltip and AT-SPI description.
class ElidedLabel : public QLabel {
    Q_OBJECT
public:
    explicit ElidedLabel(QWidget* parent = nullptr);

    void setFullText(const QString& text, Qt::TextElideMode mode = Qt::ElideMiddle);
    QString fullText() const { return m_fullText; }

protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void updateElided();

    QString m_fullText;
    Qt::TextElideMode m_elideMode = Qt::ElideMiddle;
};

// Copy-safe filesystem path / health row widget: displays optional 16x16 status icon,
// concise prefix, and middle-elided absolute path (no zero-width spaces), with keyboard-
// accessible Copy Path action and full unmodified path in tooltip / accessibleDescription.
class ElidedPathLabel : public QWidget {
    Q_OBJECT
public:
    explicit ElidedPathLabel(QWidget* parent = nullptr);

    void setPathInfo(const QString& statusPrefix,
                     const QString& fullPath,
                     const QIcon& statusIcon = QIcon(),
                     const QString& copyValueOverride = QString());

    QString fullPath() const { return m_fullPath; }

protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void updateDisplay();
    void copyToClipboard();

    IconWidget* m_iconWidget = nullptr;
    QLabel* m_textLabel = nullptr;
    QString m_prefix;
    QString m_fullPath;
    QString m_copyValue;
};

// Lightweight progressive-disclosure container for Build & Technical Details / Advanced Paths.
class CollapsibleSection : public QWidget {
    Q_OBJECT
public:
    explicit CollapsibleSection(const QString& title, QWidget* parent = nullptr);

    void setContentWidget(QWidget* content);
    void setExpanded(bool expanded);
    bool isExpanded() const;

signals:
    void toggled(bool expanded);

private:
    QToolButton* m_toggleBtn = nullptr;
    QWidget* m_content = nullptr;
    QVBoxLayout* m_layout = nullptr;
};

// QTreeWidget subclass that skips RoleIsSection headers during keyboard navigation
// and clicks without disabling parent AT-SPI tree nodes.
class AppListTree : public QTreeWidget {
    Q_OBJECT
public:
    explicit AppListTree(QWidget* parent = nullptr);

protected:
    QModelIndex moveCursor(CursorAction cursorAction, Qt::KeyboardModifiers modifiers) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    bool isSectionIndex(const QModelIndex& idx) const;
    QModelIndex firstSelectableIndex() const;
    QModelIndex lastSelectableIndex() const;
    QModelIndex nextSelectableIndex(const QModelIndex& from, int step) const;
};

} // namespace tu
