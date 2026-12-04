#include "crop_overlay.hpp"
#include "floating_pin_window.hpp"
#include "gipin_core.hpp"

#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPixmap>
#include <QTemporaryDir>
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

    void windowTitlebarHoverButtonsAndQuickSave() {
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

        QCOMPARE(w1->size(), QSize(640, 360 + gipin::kToolbarHeight));
        QCOMPARE(w1->toolbarWidget()->geometry(), QRect(0, 0, 640, gipin::kToolbarHeight));
        QCOMPARE(w2->size(), QSize(120, 100 + gipin::kToolbarHeight));
        QCOMPARE(w2->toolbarWidget()->width(), 120);

        QVERIFY(w1->actionOverlayWidget()->isHidden());
        QCOMPARE(w1->actionOverlayWidget()->size(), QSize(32, 32));
        QCOMPARE(w1->saveButton()->size(), QSize(32, 32));

        w1->show();
        w1->setHoveredForTest(true);
        QCoreApplication::processEvents();
        QVERIFY(!w1->actionOverlayWidget()->isHidden());
        const double cx = w1->actionOverlayWidget()->x() + w1->actionOverlayWidget()->width() / 2.0;
        const double cy = w1->actionOverlayWidget()->y() + w1->actionOverlayWidget()->height() / 2.0;
        QVERIFY(std::abs(cx - 320.0) <= 1.5);
        QVERIFY(std::abs(cy - (gipin::kToolbarHeight + 180.0)) <= 1.5);

        const QString saved = w1->quickSaveToScreenshots();
        QVERIFY(!saved.isEmpty());
        QVERIFY(QFileInfo::exists(saved));
        QVERIFY(QFileInfo(saved).size() > 0);

        w1->resize(900, 360 + gipin::kToolbarHeight);
        QCoreApplication::processEvents();
        QCOMPARE(w1->toolbarWidget()->width(), 640);
        QCOMPARE(w1->toolbarWidget()->x(), 130);
        w1->snapWindowToImageAspect();
        QCoreApplication::processEvents();
        QCOMPARE(w1->size(), QSize(640, 360 + gipin::kToolbarHeight));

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
};

QTEST_MAIN(GipinTest)
#include "test_gipin.moc"
