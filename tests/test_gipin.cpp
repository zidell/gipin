#include "crop_overlay.hpp"
#include "floating_pin_window.hpp"
#include "gipin_config.hpp"
#include "gipin_core.hpp"
#include "hotkey.hpp"

#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPixmap>
#include <QScreen>
#include <QTemporaryDir>
#include <QWindow>
#include <QtTest>

#include <cmath>

class GipinTest : public QObject {
    Q_OBJECT

private slots:
    void clampOpacity() {
        QCOMPARE(gipin::clampOpacity(0.0), gipin::kMinOpacity);
        QCOMPARE(gipin::clampOpacity(2.0), gipin::kMaxOpacity);
        QCOMPARE(gipin::clampOpacity(0.55), 0.55);
    }

    void detectResizeEdgesAndCursor() {
        const QRect rect(0, 0, 300, 200);
        const auto tl = gipin::detectResizeEdges(QPoint(2, 2), rect);
        QCOMPARE(tl, Qt::Edges(Qt::LeftEdge | Qt::TopEdge));
        QCOMPARE(gipin::cursorForEdges(tl), std::optional<Qt::CursorShape>(Qt::SizeFDiagCursor));

        const auto tr = gipin::detectResizeEdges(QPoint(298, 2), rect);
        QCOMPARE(tr, Qt::Edges(Qt::RightEdge | Qt::TopEdge));
        QCOMPARE(gipin::cursorForEdges(tr), std::optional<Qt::CursorShape>(Qt::SizeBDiagCursor));

        const auto right = gipin::detectResizeEdges(QPoint(296, 100), rect);
        QCOMPARE(right, Qt::Edges(Qt::RightEdge));
        QCOMPARE(gipin::cursorForEdges(right), std::optional<Qt::CursorShape>(Qt::SizeHorCursor));

        const auto bottom = gipin::detectResizeEdges(QPoint(150, 197), rect);
        QCOMPARE(bottom, Qt::Edges(Qt::BottomEdge));
        QCOMPARE(gipin::cursorForEdges(bottom), std::optional<Qt::CursorShape>(Qt::SizeVerCursor));

        const auto center = gipin::detectResizeEdges(QPoint(150, 100), rect);
        QCOMPARE(center, Qt::Edges());
        QVERIFY(!gipin::cursorForEdges(center).has_value());
    }

    void initialAndPinnedGeometry() {
        QCOMPARE(
            gipin::computeInitialWindowSize(QSize(40, 20), QSize(1920, 1080)),
            QSize(gipin::kMinWindowWidth, gipin::kToolbarHeight + gipin::kMinImageHeight));
        QCOMPARE(
            gipin::computeInitialWindowSize(QSize(900, 700), QSize(1920, 1080)),
            QSize(900, 700 + gipin::kToolbarHeight));

        const QRect screen(0, 0, 3840, 2160);
        QCOMPARE(
            gipin::computePinnedWindowGeometry(QRect(600, 400, 820, 540), screen),
            QRect(600, 400 - gipin::kToolbarHeight, 820, 540 + gipin::kToolbarHeight));
        QCOMPARE(
            gipin::computePinnedWindowGeometry(QRect(300, 4, 500, 300), screen),
            QRect(300, 0, 500, 300 + gipin::kToolbarHeight));
    }

    void titlebarAlignmentAndAspectSnap() {
        const QRectF imgRect(50.0, static_cast<double>(gipin::kToolbarHeight), 200.0, 120.0);
        QCOMPARE(gipin::computeTitlebarRect(imgRect), QRect(50, 0, 200, gipin::kToolbarHeight));

        QCOMPARE(
            gipin::computeAspectSnappedSize(QSize(400, 200), QSize(700, 200 + gipin::kToolbarHeight)),
            QSize(400, 200 + gipin::kToolbarHeight));
        QCOMPARE(
            gipin::computeAspectSnappedSize(QSize(400, 200), QSize(300, 500)),
            QSize(300, 150 + gipin::kToolbarHeight));
    }

    void wheelGestureSeparationAndSensitivity() {
        const auto h = gipin::computeWheelGesture(QPoint(21, 3), QPoint(0, 0));
        QCOMPARE(h.action, gipin::WheelAction::Opacity);
        QVERIFY(std::abs(h.value - (21.0 / gipin::kOpacityPixelDivisor)) < 1e-9);

        const auto v = gipin::computeWheelGesture(QPoint(2, 30), QPoint(0, 0));
        QCOMPARE(v.action, gipin::WheelAction::Zoom);
        QVERIFY(v.value > 1.0 && v.value < 1.08);

        const auto notch = gipin::computeWheelGesture(QPoint(0, 0), QPoint(0, 120));
        QCOMPARE(notch.action, gipin::WheelAction::Zoom);
        QVERIFY(notch.value > 1.02 && notch.value < 1.06);

        const auto altOp = gipin::computeWheelGesture(QPoint(0, 0), QPoint(0, -120), true);
        QCOMPARE(altOp.action, gipin::WheelAction::Opacity);
        QVERIFY(std::abs(altOp.value - (-120.0 / gipin::kOpacityAngleDivisor)) < 1e-9);
    }

    void nextScreenshotPathCollision() {
        QTemporaryDir td;
        QVERIFY(td.isValid());
        const QDateTime now(QDate(2026, 12, 1), QTime(19, 10, 5));
        const QString p1 = gipin::nextScreenshotPath(td.path(), now);
        QCOMPARE(QFileInfo(p1).fileName(), QStringLiteral("gipin-20261201-191005.png"));
        QFile f(p1);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
        const QString p2 = gipin::nextScreenshotPath(td.path(), now);
        QCOMPARE(QFileInfo(p2).fileName(), QStringLiteral("gipin-20261201-191005-2.png"));
    }

    void cropAndRawDecode() {
        QImage full(3840, 2160, QImage::Format_RGBX8888);
        full.fill(QColor(10, 20, 30));
        full.setDevicePixelRatio(2.0);
        const QPixmap cropped = gipin::cropPixmapForLogicalRect(full, QRect(100, 50, 300, 200), QSize(1920, 1080));
        QCOMPARE(cropped.width(), 600);
        QCOMPARE(cropped.height(), 400);
        QCOMPARE(cropped.devicePixelRatio(), 2.0);

        const int w = 4, h = 3, stride = w * 4;
        QByteArray raw;
        raw.reserve(stride * h);
        for (int i = 0; i < w * h; ++i) {
            raw.append(char(40));
            raw.append(char(120));
            raw.append(char(220));
            raw.append(char(255));
        }
        QVariantMap meta;
        meta.insert(QStringLiteral("width"), w);
        meta.insert(QStringLiteral("height"), h);
        meta.insert(QStringLiteral("stride"), stride);
        meta.insert(QStringLiteral("format"), static_cast<int>(QImage::Format_RGBX8888));
        meta.insert(QStringLiteral("scale"), 1.5);

        const QImage decoded = gipin::buildQImageFromKWinRaw(raw, meta);
        QVERIFY(!decoded.isNull());
        QCOMPARE(decoded.width(), 4);
        QCOMPARE(decoded.height(), 3);
        QCOMPARE(decoded.devicePixelRatio(), 1.5);
        QVERIFY(gipin::buildQImageFromKWinRaw(QByteArray("short"), meta).isNull());
    }

    void pngBytesEncoding() {
        QPixmap pm(32, 24);
        pm.fill(QColor(25, 160, 210));
        const QByteArray png = gipin::pixmapToPngBytes(pm);
        QVERIFY(png.startsWith("\x89PNG\r\n\x1a\n"));
    }

    void windowTitlebarWithoutCenterButtonsAndQuickSave() {
        QPixmap pm1(640, 360);
        pm1.fill(QColor(40, 120, 220));
        QPixmap pm2(120, 100);
        pm2.fill(QColor(220, 80, 40));

        QTemporaryDir td;
        QVERIFY(td.isValid());
        const QString shotsDir = td.path() + QStringLiteral("/screenshots");

        const QRect target(500, 300, 640, 360 + gipin::kToolbarHeight);
        auto *w1 = new gipin::FloatingPinWindow(pm1, 1.0, target, shotsDir);
        auto *w2 = new gipin::FloatingPinWindow(pm2, 0.6, std::nullopt, shotsDir);

        QCOMPARE(w1->geometry().marginsRemoved(w1->contentsMargins()), target);
        QCOMPARE(w1->toolbarWidget()->geometry(), QRect(w1->contentsRect().topLeft(), QSize(640, gipin::kToolbarHeight)));
        QCOMPARE(w2->contentsRect().size(), QSize(120, 100 + gipin::kToolbarHeight));
        QCOMPARE(w2->toolbarWidget()->width(), 120);

        w1->show();
        w1->setHoveredForTest(true);
        QCoreApplication::processEvents();
        QVERIFY(!w1->findChild<QWidget *>(QStringLiteral("GipinActionOverlay")));
        QVERIFY(!w1->findChild<QPushButton *>(QStringLiteral("GipinActionButton")));

        const QString saved = w1->quickSaveToScreenshots();
        QVERIFY(!saved.isEmpty());
        QVERIFY(QFileInfo::exists(saved));
        QVERIFY(QFileInfo(saved).size() > 0);
        QCOMPARE(QImage(saved), pm1.toImage());

        const QImage frame = w1->grab().toImage();
        const QRect pin = w1->contentsRect();
        const auto colorAt = [&](int y) {
            return frame.pixelColor(QPoint(pin.center().x(), y) * frame.devicePixelRatio());
        };
        const auto alphaAt = [&](int y) { return colorAt(y).alpha(); };
        QCOMPARE(colorAt(pin.bottom() + 1), QColor(255, 255, 255, 128));
        QCOMPARE(colorAt(pin.top() - 1), QColor(255, 255, 255, 128));
        QCOMPARE(colorAt(pin.bottom() + 2).red(), 0);
        QVERIFY(alphaAt(pin.bottom() + 2) >= 120);
        for (int offset = 2; offset <= pin.top(); ++offset) {
            QVERIFY(alphaAt(pin.bottom() + offset) <= 128);
        }
        QVERIFY(alphaAt(pin.bottom() + 36) > 0);
        QVERIFY(alphaAt(pin.bottom() + 36) < alphaAt(pin.bottom() + 20));
        QVERIFY(alphaAt(pin.bottom() + 5) > alphaAt(pin.top() - 5));
        QVERIFY(alphaAt(pin.bottom() + 5) > alphaAt(pin.bottom() + 12));
        QCOMPARE(alphaAt(0), 0);

        w1->resize(w1->size() + QSize(260, 0));
        QCoreApplication::processEvents();
        QCOMPARE(w1->toolbarWidget()->width(), 640);
        QCOMPARE(w1->toolbarWidget()->x(), pin.left() + 130);
        w1->snapWindowToImageAspect();
        QCoreApplication::processEvents();
        // The offscreen display can be narrower than the image at high DPI.
        const int fitWidth = qMin(640, w1->screen()->availableGeometry().width());
        QCOMPARE(w1->contentsRect(), QRect(pin.topLeft(), QSize(fitWidth,
            qRound(fitWidth * 360.0 / 640) + gipin::kToolbarHeight)));

        w1->close();
        w2->close();
    }

    void spaceCapturesActiveWindow() {
        QImage full(1920, 1080, QImage::Format_RGB32);
        full.fill(QColor(20, 30, 40));

        // Mode 1: Rect-based crop (Windows / macOS)
        gipin::ActiveWindowTarget rectTarget;
        rectTarget.globalRect = QRect(120, 80, 640, 420);
        gipin::CropOverlayWindow overlayRect(full, QRect(0, 0, 1920, 1080), rectTarget);
        QPixmap gotPm;
        std::optional<QRect> gotRect;
        int count = 0;
        QObject::connect(
            &overlayRect,
            &gipin::CropOverlayWindow::activeWindowSelected,
            [&](const QPixmap &pm, const std::optional<QRect> &rect) {
                ++count;
                gotPm = pm;
                gotRect = rect;
            });
        overlayRect.show();
        QCoreApplication::processEvents();
        QTest::keyClick(&overlayRect, Qt::Key_Space);
        QCoreApplication::processEvents();
        QCOMPARE(count, 1);
        QCOMPARE(gotPm.size(), QSize(640, 420));
        QCOMPARE(gotRect, std::optional<QRect>(QRect(120, 80, 640, 420)));

        // Mode 2: Pre-captured window image (Linux KDE KWin)
        QImage winImg(500, 320, QImage::Format_RGB32);
        winImg.fill(QColor(80, 140, 210));
        winImg.setDevicePixelRatio(2.0);
        gipin::ActiveWindowTarget imgTarget;
        imgTarget.capturedImage = winImg;
        gipin::CropOverlayWindow overlayImg(full, QRect(0, 0, 1920, 1080), imgTarget);
        QPixmap gotImgPm;
        std::optional<QRect> gotImgRect;
        int imgCount = 0;
        QObject::connect(
            &overlayImg,
            &gipin::CropOverlayWindow::activeWindowSelected,
            [&](const QPixmap &pm, const std::optional<QRect> &rect) {
                ++imgCount;
                gotImgPm = pm;
                gotImgRect = rect;
            });
        overlayImg.show();
        QCoreApplication::processEvents();
        QTest::keyClick(&overlayImg, Qt::Key_Space);
        QCoreApplication::processEvents();
        QCOMPARE(imgCount, 1);
        QCOMPARE(gotImgPm.size(), QSize(500, 320));
        QCOMPARE(gotImgPm.devicePixelRatio(), 2.0);
        QVERIFY(!gotImgRect.has_value());
    }

    void cropByClickOrDrag() {
        QImage image(400, 300, QImage::Format_RGB32);
        image.fill(Qt::blue);
        const QRect screen(500, 100, 400, 300);
        const QPoint start(40, 50), end(240, 180);
        for (QPoint delta : {QPoint(), QPoint(3, 4), QPoint(5, 0), QPoint(6, 6), end - start}) {
            gipin::CropOverlayWindow overlay(image, screen);
            QSignalSpy selected(&overlay, &gipin::CropOverlayWindow::regionSelected);
            overlay.show();
            QTest::mousePress(&overlay, Qt::LeftButton, {}, start);
            const auto markerColor = [&]() {
                const QPixmap frame = overlay.grab();
                return frame.toImage().pixelColor((start + QPoint(7, 0)) * frame.devicePixelRatio());
            };
            QCOMPARE(markerColor(), QColor(96, 200, 255));
            QTest::mouseMove(&overlay, end);
            QTest::mouseRelease(&overlay, Qt::LeftButton, {}, start + delta);
            const bool click = delta.x() <= 5;
            if (click) {
                QCOMPARE(selected.size(), 0);
                QCOMPARE(markerColor(), QColor(96, 200, 255));
                QTest::mouseMove(&overlay, end);
                QTest::mouseClick(&overlay, Qt::LeftButton, {}, end);
            }
            QCOMPARE(selected.size(), 1);
            const QRect area(start, click ? end : start + delta);
            QCOMPARE(selected.first()[1].toRect(), area.translated(screen.topLeft()));
            QCOMPARE(selected.first()[0].value<QPixmap>().size(), area.size());
        }
    }

    void positionedPinClosesAfterInitialPlacement() {
        QPixmap pm(320, 320);
        pm.fill(Qt::blue);
        // A square placement needs an initial aspect correction for the toolbar.
        gipin::FloatingPinWindow pin(pm, 1.0, QRect(150, 150, 320, 320));
        pin.setAttribute(Qt::WA_DeleteOnClose, false);
        pin.show();
        QVERIFY(QTest::qWaitForWindowExposed(&pin));
        QTRY_VERIFY_WITH_TIMEOUT(!pin.isVisible(), 4000);
    }

    void pinChangesUseFivePercentOfVisibleSize() {
        QPixmap pm(400, 168);
        pm.fill(Qt::blue);
        gipin::FloatingPinWindow small(pm), moved(pm), resized(pm);
        for (auto *pin : {&small, &moved, &resized}) {
            pin->setAttribute(Qt::WA_DeleteOnClose, false);
            pin->setFadeDelayMs(250);
            pin->show();
            QCOMPARE(pin->contentsRect().size(), QSize(400, 200));
        }
        small.move(small.pos() + QPoint(19, -9));
        small.resize(small.size() + QSize(19, 9));
        moved.move(moved.pos() - QPoint(10, 0));
        moved.move(moved.pos() - QPoint(10, 0));
        resized.resize(resized.size() - QSize(0, 10));
        QTRY_VERIFY_WITH_TIMEOUT(!small.isVisible(), 2500);
        QVERIFY(moved.isVisible());
        QVERIFY(resized.isVisible());
    }

    void onlyMovedOrResizedPinsSurviveFade() {
        QPixmap pm(300, 200);
        pm.fill(Qt::blue);
        gipin::FloatingPinWindow idle(pm, 0.6, QRect(10, 10, 320, 200)), moved(pm), scaled(pm, 0.7);
        gipin::FloatingPinWindow resized(pm), externalMove(pm), externalResize(pm);
        for (auto *pin : {&idle, &moved, &scaled, &resized, &externalMove, &externalResize}) {
            pin->setAttribute(Qt::WA_DeleteOnClose, false);
            pin->show();
        }
        idle.setHoveredForTest(true);
        externalMove.windowHandle()->setPosition(externalMove.pos() + QPoint(32, 14));
        QTest::mouseClick(&idle, Qt::LeftButton, {}, idle.rect().center());
        QTest::mousePress(&moved, Qt::LeftButton, {}, moved.rect().center());
        const QPoint oldPos = moved.pos();
        QTest::mouseMove(&moved, moved.rect().center() + QPoint(20, 20));
        QCOMPARE(moved.pos(), oldPos + QPoint(20, 20));
        QTest::mouseRelease(&moved, Qt::LeftButton);
        QTest::mousePress(&resized, Qt::LeftButton, {}, resized.rect().bottomRight());
        const QSize oldSize = resized.size();
        QTest::mouseMove(&resized, resized.rect().bottomRight() + QPoint(30, 20));
        QCOMPARE(resized.size(), oldSize + QSize(30, 20));
        QTest::mouseRelease(&resized, Qt::LeftButton);
        QTest::qWait(1850);
        QCOMPARE(idle.windowOpacity(), 1.0);
        QTest::qWait(650);
        QVERIFY(idle.isVisible());
        QVERIFY(idle.windowOpacity() > 0.25 && idle.windowOpacity() < 0.75);
        QCOMPARE(moved.windowOpacity(), 1.0);
        QCOMPARE(externalMove.windowOpacity(), 1.0);
        QVERIFY(externalResize.windowOpacity() < 1.0);
        externalResize.windowHandle()->resize(externalResize.size() + QSize(40, 30));
        QTRY_COMPARE(externalResize.windowOpacity(), 1.0);
        QVERIFY(scaled.windowOpacity() < 1.0);
        scaled.scaleBy(1.2);
        QCOMPARE(scaled.windowOpacity(), 1.0);
        QCOMPARE(scaled.opacityValue(), 0.7);
        QTRY_VERIFY_WITH_TIMEOUT(!idle.isVisible(), 850);
        QVERIFY(moved.isVisible());
        QVERIFY(resized.isVisible());
        QVERIFY(externalMove.isVisible());
        QVERIFY(externalResize.isVisible());
        QVERIFY(scaled.isVisible());
    }

    void ctrlWClosesFloatingWindow() {
        QPixmap pm(300, 200);
        pm.fill(QColor(50, 90, 150));
        gipin::FloatingPinWindow win(pm, 1.0, std::nullopt, QDir::tempPath());
        win.setAttribute(Qt::WA_DeleteOnClose, false);
        win.show();
        win.activateWindow();
        win.setFocus();
        QCoreApplication::processEvents();
        QVERIFY(win.isVisible());
        QTest::keyClick(&win, Qt::Key_W, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(!win.isVisible());
    }

    void defaultConfigTextParsesToDefaults() {
        const gipin::ConfigLoadResult r = gipin::parseConfigText(gipin::defaultConfigText());
        QVERIFY2(r.issues.isEmpty(), qPrintable(r.issues.isEmpty() ? QString() : gipin::formatConfigIssue(r.issues.first())));
        const gipin::Config d;
        QCOMPARE(r.config.opacity, d.opacity);
        QCOMPARE(r.config.opacity, gipin::kDefaultOpacity);
        QCOMPARE(r.config.screenshotsDir, d.screenshotsDir);
        QCOMPARE(r.config.autoCopy, d.autoCopy);
        QCOMPARE(r.config.autoSave, d.autoSave);
        QCOMPARE(r.config.macHotkey, d.macHotkey);
        QCOMPARE(r.setKeys.size(), 6);
        // 모든 키 위에 설명 주석이 있어야 한다
        const QStringList lines = gipin::defaultConfigText().split(QLatin1Char('\n'));
        for (int i = 0; i < lines.size(); ++i) {
            if (!lines[i].isEmpty() && !lines[i].startsWith(QLatin1Char('#'))) {
                QVERIFY(i > 0 && lines[i - 1].startsWith(QLatin1Char('#')));
            }
        }
    }

    void parseConfigValuesAndIssues() {
        const QByteArray utf8 = QByteArray("\xEF\xBB\xBF") +  // UTF-8 BOM
                                "# comment\n"
                                "opacity = 0.7   # semi\n"
                                "screenshots_dir = 'C:\\Users\\me\\Pictures'\n"
                                "auto_copy = false\n"
                                "auto_save=true\r\n"  // CRLF (Windows 메모장)
                                "mac_hotkey = \"cmd + option + F5\"\n";
        gipin::ConfigLoadResult r = gipin::parseConfigText(QString::fromUtf8(utf8));
        QVERIFY2(r.issues.isEmpty(), qPrintable(r.issues.isEmpty() ? QString() : gipin::formatConfigIssue(r.issues.first())));
        QCOMPARE(r.config.opacity, 0.7);
        QCOMPARE(r.config.screenshotsDir, QStringLiteral("C:\\Users\\me\\Pictures"));
        QCOMPARE(r.config.autoCopy, false);
        QCOMPARE(r.config.autoSave, true);
        QCOMPARE(r.config.macHotkey, QStringLiteral("cmd + option + F5"));

        r = gipin::parseConfigText(QStringLiteral("screenshots_dir = \"~/a\\\\b \\\"q\\\" \\u00e9\"\n"));
        QVERIFY(r.issues.isEmpty());
        QCOMPARE(r.config.screenshotsDir, QStringLiteral("~/a\\b \"q\" \u00e9"));

        r = gipin::parseConfigText(QStringLiteral(
            "opacity = 2\n"
            "auto_copy = \"no\"\n"
            "auto_save = True\n"
            "mac_hotkey = \"Shift\"\n"
            "unknown_key = 1\n"
            "[section]\n"
            "opacity = 0.5\n"
            "screenshots_dir = \"C:\\Users\"\n"
            "no equals sign\n"));
        QCOMPARE(r.issues.size(), 9);
        QCOMPARE(r.issues[0].line, 1);
        QCOMPARE(r.issues[0].key, QStringLiteral("opacity"));
        QCOMPARE(r.issues[6].key, QStringLiteral("opacity"));  // 같은 키 두 번
        // 문제가 있는 키는 기본값 유지
        const gipin::Config d;
        QCOMPARE(r.config.opacity, d.opacity);
        QCOMPARE(r.config.autoCopy, d.autoCopy);
        QCOMPARE(r.config.macHotkey, d.macHotkey);
        QVERIFY(r.setKeys.isEmpty());
    }

    void appIconIsAlwaysAvailable() {
        QVERIFY(!QIcon(QStringLiteral(":/gipin.png")).pixmap(32, 32).isNull());
        QVERIFY(!gipin::loadAppIcon().isNull());
    }

    void hotkeyRoundTrip() {
        const auto parsed = gipin::parseHotkey(QStringLiteral("ctrl + shift + 4"));
        QVERIFY(parsed.has_value());
        QCOMPARE(gipin::formatHotkey(*parsed), QStringLiteral("Ctrl+Shift+4"));
        const auto back = gipin::hotkeyFromSequence(gipin::sequenceFromHotkey(*parsed));
        QVERIFY(back.has_value());
        QCOMPARE(gipin::formatHotkey(*back), QStringLiteral("Ctrl+Shift+4"));
        // Shift+4가 기호($)로 들어와도 같은 단축키다.
        const auto symbol = gipin::hotkeyFromSequence(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Dollar));
        QVERIFY(symbol.has_value());
        QCOMPARE(symbol->key, int(Qt::Key_4));
        QCOMPARE(gipin::effectiveHotkey(gipin::Config{}), gipin::defaultHotkeyText());
    }

    void updateKeepsCommentsAndAppendsMissingKeys() {
        const QString before = QStringLiteral(
            "# 내 메모\nauto_save = true  # 저장 # 메모\nscreenshots_dir = 'a#b'\n");
        const QString after = gipin::updateConfigText(
            before, {{QStringLiteral("auto_save"), QStringLiteral("false")},
                     {QStringLiteral("screenshots_dir"), gipin::tomlQuote(QStringLiteral("C:\\shots"))},
                     {QStringLiteral("fade_after_seconds"), QStringLiteral("0.0")}});
        QVERIFY(after.startsWith(QStringLiteral("# 내 메모\nauto_save = false  # 저장 # 메모\n")));
        const auto loaded = gipin::parseConfigText(after);
        QVERIFY(loaded.issues.isEmpty());
        QCOMPARE(loaded.config.autoSave, false);
        QCOMPARE(loaded.config.screenshotsDir, QStringLiteral("C:\\shots"));
        QCOMPARE(loaded.config.fadeAfterSeconds, 0.0);
    }

    void validateHotkeyGrammar() {
        QVERIFY(!gipin::validateHotkey(QStringLiteral("Cmd+Shift+4")).has_value());
        QVERIFY(!gipin::validateHotkey(QStringLiteral("ctrl+alt+z")).has_value());
        QVERIFY(!gipin::validateHotkey(QStringLiteral("Command+F12")).has_value());
        QVERIFY(gipin::validateHotkey(QStringLiteral("4")).has_value());
        QVERIFY(gipin::validateHotkey(QStringLiteral("Cmd+Shift")).has_value());
        QVERIFY(gipin::validateHotkey(QStringLiteral("Cmd+4+5")).has_value());
        QVERIFY(gipin::validateHotkey(QStringLiteral("Cmd+F13")).has_value());
        QVERIFY(!gipin::validateHotkey(QStringLiteral("Super+4")).has_value());
        QVERIFY(gipin::validateHotkey(QStringLiteral("Hyper+4")).has_value());
    }

    void writeDefaultConfigDoesNotOverwrite() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString path = tmp.filePath(QStringLiteral("nested/gipin/config.toml"));
        bool created = false;
        QVERIFY(gipin::writeDefaultConfigIfMissing(path, &created));
        QVERIFY(created);
        QCOMPARE(gipin::loadConfigFile(path).issues.size(), 0);

        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("opacity = 0.4\n");
        f.close();
        QVERIFY(gipin::writeDefaultConfigIfMissing(path, &created));
        QVERIFY(!created);
        const gipin::ConfigLoadResult r = gipin::loadConfigFile(path);
        QVERIFY(r.fileExists);
        QCOMPARE(r.config.opacity, 0.4);

        const gipin::ConfigLoadResult missing = gipin::loadConfigFile(tmp.filePath(QStringLiteral("none.toml")));
        QVERIFY(!missing.fileExists);
        QVERIFY(missing.issues.isEmpty());
    }

    void resolveScreenshotsDirPriority() {
        const QByteArray savedEnv = qgetenv("GIPIN_SCREENSHOTS_DIR");
        qunsetenv("GIPIN_SCREENSHOTS_DIR");
        gipin::Config c;
        QCOMPARE(gipin::resolveScreenshotsDir(std::nullopt, c).source, gipin::ValueSource::Default);
        QCOMPARE(gipin::resolveScreenshotsDir(std::nullopt, c).value, gipin::osDefaultScreenshotsDir());
        c.screenshotsDir = QStringLiteral("~/from-config");
        auto r = gipin::resolveScreenshotsDir(std::nullopt, c);
        QCOMPARE(r.source, gipin::ValueSource::ConfigFile);
        QCOMPARE(r.value, QDir::homePath() + QStringLiteral("/from-config"));
        qputenv("GIPIN_SCREENSHOTS_DIR", "/from-env");
        QCOMPARE(gipin::resolveScreenshotsDir(std::nullopt, c).source, gipin::ValueSource::Environment);
        r = gipin::resolveScreenshotsDir(QStringLiteral("/from-cli"), c);
        QCOMPARE(r.source, gipin::ValueSource::CommandLine);
        QCOMPARE(r.value, QStringLiteral("/from-cli"));
        if (savedEnv.isNull()) {
            qunsetenv("GIPIN_SCREENSHOTS_DIR");
        } else {
            qputenv("GIPIN_SCREENSHOTS_DIR", savedEnv);
        }
    }

    void configFilePathFollowsPlatformConvention() {
        const QString path = QDir::fromNativeSeparators(gipin::configFilePath());
        QVERIFY(path.endsWith(QStringLiteral("/gipin/config.toml")));
#if defined(Q_OS_LINUX)
        const QByteArray saved = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", "/tmp/xdg-test");
        QCOMPARE(gipin::configFilePath(), QStringLiteral("/tmp/xdg-test/gipin/config.toml"));
        if (saved.isNull()) {
            qunsetenv("XDG_CONFIG_HOME");
        } else {
            qputenv("XDG_CONFIG_HOME", saved);
        }
#endif
    }
};

QTEST_MAIN(GipinTest)
#include "test_gipin.moc"
