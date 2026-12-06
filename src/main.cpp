#include "crop_overlay.hpp"
#include "floating_pin_window.hpp"
#include "gipin_core.hpp"
#if defined(Q_OS_MACOS)
#include "mac_window.hpp"
#endif

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QPixmap>
#include <QScreen>
#include <QTextStream>

#include <future>
#include <optional>

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QString::fromLatin1(gipin::kAppName));
    app.setDesktopFileName(QString::fromLatin1(gipin::kAppId));

    const QIcon icon = gipin::loadAppIcon();
    if (!icon.isNull()) {
        app.setWindowIcon(icon);
    }

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("화면 영역을 크롭해 리사이즈·투명도 조절이 가능한 플로팅 창으로 띄웁니다."));
    parser.addHelpOption();
    parser.addPositionalArgument(QStringLiteral("image"), QStringLiteral("캡처 대신 바로 플로팅할 이미지 파일 경로"), QStringLiteral("[image]"));

    QCommandLineOption opacityOpt(
        QStringLiteral("opacity"),
        QStringLiteral("초기 투명도 (0.15 ~ 1.0, 기본값: 1.0)"),
        QStringLiteral("value"),
        QStringLiteral("1.0"));
    QCommandLineOption geometryOpt(
        QStringLiteral("geometry"),
        QStringLiteral("초기 창 위치 및 크기 (X,Y,W,H)"),
        QStringLiteral("X,Y,W,H"));
    QCommandLineOption shotsDirOpt(
        QStringLiteral("screenshots-dir"),
        QStringLiteral("자동 저장 폴더 경로 (환경변수 GIPIN_SCREENSHOTS_DIR 지원)"),
        QStringLiteral("dir"),
        gipin::defaultScreenshotsDir());

    parser.addOption(opacityOpt);
    parser.addOption(geometryOpt);
    parser.addOption(shotsDirOpt);
    parser.process(app);

    bool okOpacity = false;
    const double initialOpacity = parser.value(opacityOpt).toDouble(&okOpacity);
    const double opacity = okOpacity ? gipin::clampOpacity(initialOpacity) : gipin::kDefaultOpacity;

    std::optional<QRect> geometryArg;
    if (parser.isSet(geometryOpt)) {
        geometryArg = gipin::parseGeometryArg(parser.value(geometryOpt));
        if (!geometryArg.has_value()) {
            QTextStream(stderr) << "gipin: --geometry는 X,Y,W,H 형식의 정수여야 합니다.\n";
            return 2;
        }
    }

    QString screenshotsDir = parser.value(shotsDirOpt).trimmed();
    if (screenshotsDir.startsWith(QStringLiteral("~/"))) {
        screenshotsDir = QDir::homePath() + screenshotsDir.mid(1);
    }

    QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    QRect screenGeom = screen ? screen->geometry() : QRect(0, 0, 1920, 1080);
    const double dpr = screen ? screen->devicePixelRatio() : 1.0;

    const QStringList positional = parser.positionalArguments();
    if (!positional.isEmpty()) {
        QString imagePath = positional.first();
        if (imagePath.startsWith(QStringLiteral("~/"))) {
            imagePath = QDir::homePath() + imagePath.mid(1);
        }
        QPixmap pixmap(imagePath);
        if (pixmap.isNull()) {
            QTextStream(stderr) << "gipin: 이미지를 열 수 없습니다: " << imagePath << "\n";
            return 1;
        }
        auto *window = new gipin::FloatingPinWindow(pixmap, opacity, geometryArg, screenshotsDir);
        if (!icon.isNull()) {
            window->setWindowIcon(icon);
        }
        window->show();
        return app.exec();
    }

#if defined(GIPIN_HAVE_DBUS)
    auto activeWindowFuture = std::async(std::launch::async, [dpr]() {
        return gipin::captureActiveWindowTarget(dpr, nullptr);
    });
    gipin::ScreenCaptureResult capture = gipin::captureCurrentScreen(dpr, screen);
    gipin::ActiveWindowTarget activeWindow = activeWindowFuture.get();
#else
    gipin::ActiveWindowTarget activeWindow = gipin::captureActiveWindowTarget(dpr, screen);
    gipin::ScreenCaptureResult capture = gipin::captureCurrentScreen(dpr, screen);
#endif
    if (capture.image.isNull()) {
        return 0;
    }

    if (!capture.screenName.isEmpty()) {
        for (QScreen *candidate : QGuiApplication::screens()) {
            if (candidate && candidate->name() == capture.screenName) {
                screenGeom = candidate->geometry();
                break;
            }
        }
    }

    auto *overlay = new gipin::CropOverlayWindow(capture.image, screenGeom, activeWindow);
    overlay->setAttribute(Qt::WA_DeleteOnClose, true);

    auto showPinnedWindow = [screenGeom, opacity, screenshotsDir, icon](
                                const QPixmap &cropped,
                                const std::optional<QRect> &globalSel) {
        if (cropped.isNull()) {
            QApplication::quit();
            return;
        }
        std::optional<QRect> targetGeom;
        if (globalSel.has_value() && globalSel->isValid()) {
            targetGeom = gipin::computePinnedWindowGeometry(*globalSel, screenGeom);
        }
        auto *window = new gipin::FloatingPinWindow(cropped, opacity, targetGeom, screenshotsDir);
        if (!icon.isNull()) {
            window->setWindowIcon(icon);
        }
        window->show();
        gipin::forceActivatePlatformWindow(window);
        window->copyToClipboard();
        window->quickSaveToScreenshots();
    };

    QObject::connect(
        overlay,
        &gipin::CropOverlayWindow::regionSelected,
        &app,
        [showPinnedWindow](const QPixmap &cropped, const QRect &globalSel) {
            showPinnedWindow(cropped, globalSel);
        });
    QObject::connect(
        overlay,
        &gipin::CropOverlayWindow::activeWindowSelected,
        &app,
        showPinnedWindow);
    QObject::connect(overlay, &gipin::CropOverlayWindow::cancelled, &app, &QApplication::quit);

#if defined(Q_OS_MACOS)
    overlay->setGeometry(screenGeom);
    overlay->show();
    gipin::configureMacOverlayWindow(overlay);
#elif defined(Q_OS_WIN)
    overlay->setGeometry(screenGeom);
    overlay->show();
    gipin::forceActivatePlatformWindow(overlay);
#else
    overlay->showFullScreen();
    gipin::forceActivatePlatformWindow(overlay);
#endif
    return app.exec();
}
