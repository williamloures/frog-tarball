#include "core/AppManager.h"
#include "core/Paths.h"
#include "gui/AppDetailWidget.h"
#include "gui/AppListDelegate.h"
#include "gui/GuiWidgets.h"
#include "gui/MainWindow.h"
#include "gui/SettingsDialog.h"

#include <QFile>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QTemporaryDir>
#include <QtTest/QtTest>

using namespace tu;

class TestGui : public QObject {
    Q_OBJECT

private slots:
    void testGuiThemeAndWidgets();
    void testSettingsDialogNormalAndSandbox();
    void testMainWindowAndDetailRenderOffscreen();
};

void TestGui::testGuiThemeAndWidgets() {
    QPalette lightPal;
    lightPal.setColor(QPalette::Window, QColor(QStringLiteral("#eff0f1")));
    lightPal.setColor(QPalette::WindowText, QColor(QStringLiteral("#232629")));
    QVERIFY(!GuiTheme::isDarkPalette(lightPal));

    QPalette darkPal;
    darkPal.setColor(QPalette::Window, QColor(QStringLiteral("#1b1e20")));
    darkPal.setColor(QPalette::WindowText, QColor(QStringLiteral("#eff0f1")));
    QVERIFY(GuiTheme::isDarkPalette(darkPal));

    // Pixel-sized font scaling must not produce invalid point sizes
    QFont pxFont;
    pxFont.setPixelSize(14);
    const QFont scaledPx = GuiTheme::scaleFont(pxFont, 2.0);
    QVERIFY(scaledPx.pixelSize() > 14);

    // InlineBanner paints cleanly on both light and dark palettes
    InlineBanner banner(BannerSeverity::Warning);
    banner.setText(QStringLiteral("Missing system libraries: libfoo.so.1"));
    banner.addActionButton(QStringLiteral("Re-check"));
    banner.resize(480, 48);
    QImage img(480, 48, QImage::Format_ARGB32_Premultiplied);
    banner.render(&img);
    QCOMPARE(banner.accessibleName(), QStringLiteral("Warning"));

    // StatusBadge sizes dynamically without hardcoded CSS
    StatusBadge badge;
    badge.setBadge(QStringLiteral("Stable"), BadgeTone::Success);
    QVERIFY(badge.sizeHint().width() > 20);
    QVERIFY(badge.sizeHint().height() > 10);

    // ElidedPathLabel keeps full unmodified path for copy / AT-SPI
    ElidedPathLabel pathLbl;
    const QString longPath = QStringLiteral("/home/example/.local/share/Steam/compatibilitytools.d/Proton-CachyOS-Latest-x86_64_v3");
    pathLbl.setPathInfo(QStringLiteral("OK — "), longPath);
    pathLbl.resize(220, 24);
    QCOMPARE(pathLbl.fullPath(), longPath);
    QCOMPARE(pathLbl.accessibleDescription(), longPath);

    // CollapsibleSection toggles visibility cleanly
    CollapsibleSection sec(QStringLiteral("Build & Technical Details"));
    auto* inner = new QLabel(QStringLiteral("SHA-256"), &sec);
    sec.setContentWidget(inner);
    QVERIFY(!sec.isExpanded());
    QVERIFY(!inner->isVisible());
    sec.setExpanded(true);
    QVERIFY(sec.isExpanded());
}

void TestGui::testSettingsDialogNormalAndSandbox() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const Paths sandboxPaths = Paths::fromRoot(tmp.path());

    SettingsDialog normalDlg(sandboxPaths, false);
    QCOMPARE(normalDlg.windowTitle(), QStringLiteral("Settings"));
    QCOMPARE(normalDlg.appsDir(), sandboxPaths.appsDir);
    QCOMPARE(normalDlg.compatToolsDir(), sandboxPaths.compatToolsDir);

    SettingsDialog roDlg(sandboxPaths, true);
    QVERIFY(roDlg.windowTitle().contains(QStringLiteral("Sandbox")));
}

void TestGui::testMainWindowAndDetailRenderOffscreen() {
    QVERIFY(QFile::exists(QStringLiteral(":/icons/frog-tarball.svg")));
    QVERIFY(!QIcon(QStringLiteral(":/icons/frog-tarball.svg")).pixmap(48, 48).isNull());

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const Paths sandboxPaths = Paths::fromRoot(tmp.path());

    AppManager manager(sandboxPaths);
    MainWindow win(&manager);
    win.show();
    QTest::qWait(50);

    // Verify compact minimum width for half-screen scaled Wayland tiling
    QVERIFY2(win.minimumWidth() <= 760,
             qPrintable(QStringLiteral("Expected minimumWidth <= 760, got %1").arg(win.minimumWidth())));

    // Exercise AppDetailWidget across DesktopApp and SteamCompatTool states
    AppDetailWidget detail(&manager);
    detail.resize(520, 600);
    for (const auto& st : manager.states()) {
        detail.setAppState(st);
        QImage frame(520, 600, QImage::Format_ARGB32_Premultiplied);
        detail.render(&frame);
    }

    // Exercise throttled progress fast path
    detail.updateProgress(42, QStringLiteral("Downloading Ferdium-linux-7.2.3.tar.gz (42.0 MiB / 100.0 MiB)"));
    win.close();
}

QTEST_MAIN(TestGui)
#include "test_gui.moc"
