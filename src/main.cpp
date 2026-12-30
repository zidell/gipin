#include "crop_overlay.hpp"
#include "floating_pin_window.hpp"
#include "gipin_config.hpp"
#include "gipin_core.hpp"
#include "tray_app.hpp"
#if defined(Q_OS_MACOS)
#include "mac_window.hpp"
#endif
#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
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

#include <cstdio>
#include <future>
#include <optional>

namespace {

#if defined(Q_OS_WIN)
// gipin.exe는 WIN32(GUI) 서브시스템이라 콘솔에서 실행하면 stdout이 없다. 파이프·리다이렉트가 아니면 부모 콘솔에 붙는다.
void prepareConsoleOutput() {
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out != nullptr && out != INVALID_HANDLE_VALUE && GetFileType(out) != FILE_TYPE_UNKNOWN) {
        return;
    }
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE *ignored = nullptr;
        freopen_s(&ignored, "CONOUT$", "w", stdout);
        freopen_s(&ignored, "CONOUT$", "w", stderr);
        SetConsoleOutputCP(CP_UTF8);
    }
}
#else
void prepareConsoleOutput() {}
#endif

struct CliOptions {
    QCommandLineOption opacity{
        QStringLiteral("opacity"),
        QStringLiteral("초기 투명도 (0.15 ~ 1.0). 생략하면 config.toml의 opacity"),
        QStringLiteral("value")};
    QCommandLineOption geometry{
        QStringLiteral("geometry"),
        QStringLiteral("초기 창 위치 및 크기 (X,Y,W,H)"),
        QStringLiteral("X,Y,W,H")};
    QCommandLineOption screenshotsDir{
        QStringLiteral("screenshots-dir"),
        QStringLiteral("자동 저장 폴더. 우선순위: 이 인자 > 환경변수 GIPIN_SCREENSHOTS_DIR > config.toml > OS 기본"),
        QStringLiteral("dir")};
    QCommandLineOption tray{
        {QStringLiteral("tray"), QStringLiteral("hotkey")},
        QStringLiteral("트레이·메뉴바에 상주하며 전역 단축키를 받습니다 (macOS는 인자 없이 실행해도 상주)")};
    QCommandLineOption capture{
        QStringLiteral("capture"),
        QStringLiteral("바로 영역 캡처 (Windows·Linux는 인자 없이 실행해도 같음)")};
    QCommandLineOption settings{
        QStringLiteral("settings"),
        QStringLiteral("설정 창 열기")};
    QCommandLineOption configPath{
        QStringLiteral("config-path"),
        QStringLiteral("실제 사용자 설정 파일(config.toml)의 절대 경로를 출력하고 종료 (파일이 없으면 생성될 위치)")};
    QCommandLineOption printDefaultConfig{
        QStringLiteral("print-default-config"),
        QStringLiteral("항목 설명 주석이 포함된 기본 config.toml을 출력하고 종료")};
    QCommandLineOption initConfig{
        QStringLiteral("init-config"),
        QStringLiteral("설정 파일이 없으면 주석 포함 기본 파일을 만들고 종료 (기존 파일은 덮어쓰지 않음)")};
    QCommandLineOption checkConfig{
        QStringLiteral("check-config"),
        QStringLiteral("설정 파일을 검사해 문제 줄·허용값을 출력하고 종료 (문제가 있으면 종료 코드 1)")};
    QCommandLineOption showConfig{
        QStringLiteral("show-config"),
        QStringLiteral("지금 실행하면 적용될 설정 값과 출처를 출력하고 종료")};
};

void configureParser(QCommandLineParser &parser, const CliOptions &o) {
    const QString readme = gipin::installedReadmePath();
    parser.setApplicationDescription(
        QStringLiteral(
            "화면 영역을 크롭해 리사이즈·투명도 조절이 가능한 플로팅 창으로 띄웁니다.\n"
            "\n"
            "환경설정 파일: %1\n"
            "  TOML 형식이며 각 항목 위에 의미·허용값·기본값 주석이 있습니다. 파일을 고친 뒤 다음 캡처부터 반영됩니다.\n"
            "  파일이 없으면 gipin --init-config 로 만들고, 고친 뒤 gipin --check-config 로 검사합니다.\n"
            "설치 안내: %2")
            .arg(gipin::configFilePath(),
                 readme.isEmpty() ? QStringLiteral("readme.txt (실행 파일 옆, macOS 앱 번들 Resources, Linux ~/.local/share/doc/gipin)")
                                  : readme));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("image"), QStringLiteral("캡처 대신 바로 플로팅할 이미지 파일 경로"), QStringLiteral("[image]"));
    parser.addOptions({o.opacity, o.geometry, o.screenshotsDir, o.configPath, o.printDefaultConfig, o.initConfig,
                       o.checkConfig, o.showConfig, o.tray, o.capture, o.settings});
}

// 도움말·버전·설정 명령은 GUI 생성·화면 캡처 전에 처리한다.
bool wantsNoGuiCommand(int argc, char *argv[]) {
    static const QStringList noGui = {
        QStringLiteral("-h"), QStringLiteral("--help"), QStringLiteral("-?"), QStringLiteral("--help-all"),
        QStringLiteral("-v"), QStringLiteral("--version"),
    };
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (noGui.contains(arg) || gipin::isConfigCommandArgument(arg)) {
            return true;
        }
    }
    return false;
}

void setupApplicationIdentity() {
    QCoreApplication::setApplicationName(QString::fromLatin1(gipin::kAppName));
    QCoreApplication::setApplicationVersion(QStringLiteral(GIPIN_VERSION));
}

}  // namespace

int main(int argc, char *argv[]) {
    if (wantsNoGuiCommand(argc, argv)) {
        prepareConsoleOutput();
        QCoreApplication app(argc, argv);
        setupApplicationIdentity();
        if (auto code = gipin::runConfigCommand(app.arguments())) {
            return *code;
        }
        CliOptions options;
        QCommandLineParser parser;
        configureParser(parser, options);
        // showHelp()는 Windows GUI 실행 파일에서 메시지 상자로 뜰 수 있어 stdout에 직접 쓴다.
        parser.parse(app.arguments());
        const bool wantsVersion = parser.isSet(QStringLiteral("version"));
        const QString text = wantsVersion && !parser.isSet(QStringLiteral("help"))
                                 ? QStringLiteral("%1 %2\n").arg(QCoreApplication::applicationName(),
                                                                  QCoreApplication::applicationVersion())
                                 : parser.helpText();
        const QByteArray bytes = text.toUtf8();
        std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stdout);
        std::fflush(stdout);
        return 0;
    }

    QApplication app(argc, argv);
    setupApplicationIdentity();
    app.setDesktopFileName(QString::fromLatin1(gipin::kAppId));

    const QIcon icon = gipin::loadAppIcon();
    if (!icon.isNull()) {
        app.setWindowIcon(icon);
    }

    CliOptions options;
    QCommandLineParser parser;
    configureParser(parser, options);
    parser.process(app);

    if (parser.isSet(options.settings)) {
        return gipin::runSettings(app);
    }
    bool tray = parser.isSet(options.tray);
#if defined(Q_OS_MACOS)
    // .app을 그냥 실행하면 메뉴바에 상주한다.
    tray = tray || app.arguments().size() == 1;
#endif
    if (tray) {
        return gipin::runTray(app);
    }

    // 첫 실행이면 주석 포함 기본 설정 파일을 만들어 둔다(있으면 건드리지 않음).
    const QString configPath = gipin::configFilePath();
    gipin::writeDefaultConfigIfMissing(configPath);
    const gipin::ConfigLoadResult loaded = gipin::loadConfigFile(configPath);
    for (const gipin::ConfigIssue &issue : loaded.issues) {
        QTextStream(stderr) << "gipin: " << configPath << ": " << gipin::formatConfigIssue(issue) << "\n";
    }
    const gipin::Config &config = loaded.config;

    double opacity = gipin::clampOpacity(config.opacity);
    if (parser.isSet(options.opacity)) {
        bool okOpacity = false;
        const double cliOpacity = parser.value(options.opacity).toDouble(&okOpacity);
        if (!okOpacity) {
            QTextStream(stderr) << "gipin: --opacity는 0.15 ~ 1.0 사이 숫자여야 합니다.\n";
            return 2;
        }
        opacity = gipin::clampOpacity(cliOpacity);
    }

    std::optional<QRect> geometryArg;
    if (parser.isSet(options.geometry)) {
        geometryArg = gipin::parseGeometryArg(parser.value(options.geometry));
        if (!geometryArg.has_value()) {
            QTextStream(stderr) << "gipin: --geometry는 X,Y,W,H 형식의 정수여야 합니다.\n";
            return 2;
        }
    }

    const QString screenshotsDir =
        gipin::resolveScreenshotsDir(
            parser.isSet(options.screenshotsDir) ? std::optional<QString>(parser.value(options.screenshotsDir))
                                                 : std::nullopt,
            config)
            .value;

    const int fadeDelayMs = qRound(config.fadeAfterSeconds * 1000);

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
        window->setFadeDelayMs(fadeDelayMs);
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

    const bool autoCopy = config.autoCopy;
    const bool autoSave = config.autoSave;
    auto showPinnedWindow = [screenGeom, opacity, screenshotsDir, icon, autoCopy, autoSave, fadeDelayMs](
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
        window->setFadeDelayMs(fadeDelayMs);
        window->show();
        gipin::forceActivatePlatformWindow(window);
        if (autoCopy) {
            window->copyToClipboard();
        }
        if (autoSave) {
            window->quickSaveToScreenshots();
        }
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
