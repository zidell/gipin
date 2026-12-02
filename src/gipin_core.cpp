#include "gipin_core.hpp"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QProcess>
#include <QScreen>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QWidget>

#if defined(GIPIN_HAVE_DBUS)
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(GIPIN_HAVE_DBUS)
#include <cerrno>
#include <thread>
#include <unistd.h>
#endif

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

#if defined(Q_OS_MACOS)
#include "mac_window.hpp"
#endif

namespace gipin {

double clampOpacity(double value) {
    return std::clamp(value, kMinOpacity, kMaxOpacity);
}

Qt::Edges detectResizeEdges(const QPoint &pos, const QRect &rect, int margin) {
    Qt::Edges edges;
    if (pos.x() <= margin) {
        edges |= Qt::LeftEdge;
    } else if (pos.x() >= rect.width() - margin) {
        edges |= Qt::RightEdge;
    }
    if (pos.y() <= margin) {
        edges |= Qt::TopEdge;
    } else if (pos.y() >= rect.height() - margin) {
        edges |= Qt::BottomEdge;
    }
    return edges;
}

std::optional<Qt::CursorShape> cursorForEdges(Qt::Edges edges) {
    if (!edges) {
        return std::nullopt;
    }
    const bool left = edges.testFlag(Qt::LeftEdge);
    const bool right = edges.testFlag(Qt::RightEdge);
    const bool top = edges.testFlag(Qt::TopEdge);
    const bool bottom = edges.testFlag(Qt::BottomEdge);
    if ((left && top) || (right && bottom)) {
        return Qt::SizeFDiagCursor;
    }
    if ((right && top) || (left && bottom)) {
        return Qt::SizeBDiagCursor;
    }
    if (left || right) {
        return Qt::SizeHorCursor;
    }
    if (top || bottom) {
        return Qt::SizeVerCursor;
    }
    return std::nullopt;
}

QSize computeInitialWindowSize(
    const QSize &logicalImageSize,
    const QSize &availableSize,
    int toolbarHeight) {
    const int imgW = std::max(1, logicalImageSize.width());
    const int imgH = std::max(1, logicalImageSize.height());

    const int maxW = std::max(kMinWindowWidth, availableSize.width());
    const int maxH = std::max(kMinImageHeight, availableSize.height() - toolbarHeight);

    const double scale = std::min({1.0, static_cast<double>(maxW) / imgW, static_cast<double>(maxH) / imgH});
    const int targetW = std::max(kMinWindowWidth, static_cast<int>(std::lround(imgW * scale)));
    const int targetH = std::max(kMinImageHeight, static_cast<int>(std::lround(imgH * scale)));
    return QSize(targetW, toolbarHeight + targetH);
}

QRect computePinnedWindowGeometry(
    const QRect &selectionGlobalRect,
    const QRect &screenGeometry,
    int toolbarHeight) {
    const int selW = std::max(1, selectionGlobalRect.width());
    const int selH = std::max(1, selectionGlobalRect.height());

    const int winW = std::min(screenGeometry.width(), std::max(kMinWindowWidth, selW));
    const int winH = std::min(screenGeometry.height(), toolbarHeight + std::max(kMinImageHeight, selH));

    const int targetX = selectionGlobalRect.x() - (winW - selW) / 2;
    const int targetY = selectionGlobalRect.y() - toolbarHeight;

    const int minX = screenGeometry.x();
    const int maxX = screenGeometry.x() + std::max(0, screenGeometry.width() - winW);
    const int minY = screenGeometry.y();
    const int maxY = screenGeometry.y() + std::max(0, screenGeometry.height() - winH);

    return QRect(
        std::clamp(targetX, minX, maxX),
        std::clamp(targetY, minY, maxY),
        winW,
        winH);
}

QSize computeAspectSnappedSize(
    const QSize &logicalImageSize,
    const QSize &currentSize,
    const std::optional<QSize> &maxSize,
    int toolbarHeight) {
    const int imgW = std::max(1, logicalImageSize.width());
    const int imgH = std::max(1, logicalImageSize.height());
    const int curW = std::max(kMinWindowWidth, currentSize.width());
    const int curH = std::max(kMinImageHeight, currentSize.height() - toolbarHeight);

    double scale = std::min(static_cast<double>(curW) / imgW, static_cast<double>(curH) / imgH);
    if (maxSize.has_value()) {
        const int maxImgH = std::max(kMinImageHeight, maxSize->height() - toolbarHeight);
        scale = std::min({scale, static_cast<double>(maxSize->width()) / imgW, static_cast<double>(maxImgH) / imgH});
    }

    const double minScale = std::max(
        static_cast<double>(kMinWindowWidth) / imgW,
        static_cast<double>(kMinImageHeight) / imgH);
    scale = std::max(scale, minScale);

    int snappedW = std::max(kMinWindowWidth, static_cast<int>(std::lround(imgW * scale)));
    int snappedH = toolbarHeight + std::max(kMinImageHeight, static_cast<int>(std::lround(imgH * scale)));
    if (maxSize.has_value()) {
        snappedW = std::min(snappedW, maxSize->width());
        snappedH = std::min(snappedH, maxSize->height());
    }
    return QSize(snappedW, snappedH);
}

QRect computeTitlebarRect(const QRectF &imageRect, int toolbarHeight) {
    const int x = static_cast<int>(std::lround(imageRect.x()));
    const int w = std::max(1, static_cast<int>(std::lround(imageRect.width())));
    const int y = std::max(0, static_cast<int>(std::lround(imageRect.y())) - toolbarHeight);
    return QRect(x, y, w, toolbarHeight);
}

QRectF computeScaledImageRect(const QSize &imageSize, const QRect &canvasRect) {
    if (imageSize.width() <= 0 || imageSize.height() <= 0) {
        return QRectF(canvasRect);
    }
    if (canvasRect.width() <= 0 || canvasRect.height() <= 0) {
        return QRectF();
    }
    const double scale = std::min(
        static_cast<double>(canvasRect.width()) / imageSize.width(),
        static_cast<double>(canvasRect.height()) / imageSize.height());
    const double drawW = imageSize.width() * scale;
    const double drawH = imageSize.height() * scale;
    const double x = canvasRect.x() + (canvasRect.width() - drawW) / 2.0;
    const double y = canvasRect.y() + (canvasRect.height() - drawH) / 2.0;
    return QRectF(x, y, drawW, drawH);
}

WheelGestureResult computeWheelGesture(
    const QPoint &pixelDelta,
    const QPoint &angleDelta,
    bool altOrShift) {
    const bool usePixel = (pixelDelta.x() != 0) || (pixelDelta.y() != 0);
    const double dx = usePixel ? static_cast<double>(pixelDelta.x()) : static_cast<double>(angleDelta.x());
    const double dy = usePixel ? static_cast<double>(pixelDelta.y()) : static_cast<double>(angleDelta.y());

    if (dx == 0.0 && dy == 0.0) {
        return {};
    }

    if (std::abs(dx) > std::abs(dy) * 1.15) {
        const double divisor = usePixel ? kOpacityPixelDivisor : kOpacityAngleDivisor;
        return {WheelAction::Opacity, dx / divisor};
    }

    if (dy == 0.0) {
        return {};
    }

    if (altOrShift) {
        const double divisor = usePixel ? kOpacityPixelDivisor : kOpacityAngleDivisor;
        return {WheelAction::Opacity, dy / divisor};
    }

    const double divisor = usePixel ? kZoomPixelDivisor : kZoomAngleDivisor;
    return {WheelAction::Zoom, std::exp(dy / divisor)};
}

QString formatPlacementTitle(const QRect &geom) {
    return QStringLiteral("%1@%2,%3,%4,%5")
        .arg(QString::fromLatin1(kAppName))
        .arg(geom.x())
        .arg(geom.y())
        .arg(geom.width())
        .arg(geom.height());
}

std::optional<QRect> parseGeometryArg(const QString &value) {
    const QStringList parts = value.split(QLatin1Char(','));
    if (parts.size() != 4) {
        return std::nullopt;
    }
    bool ok0 = false, ok1 = false, ok2 = false, ok3 = false;
    const int x = parts[0].trimmed().toInt(&ok0);
    const int y = parts[1].trimmed().toInt(&ok1);
    const int w = parts[2].trimmed().toInt(&ok2);
    const int h = parts[3].trimmed().toInt(&ok3);
    if (!ok0 || !ok1 || !ok2 || !ok3 || w <= 0 || h <= 0) {
        return std::nullopt;
    }
    return QRect(x, y, w, h);
}

QString defaultScreenshotsDir() {
    const QString env = qEnvironmentVariable("GIPIN_SCREENSHOTS_DIR").trimmed();
    if (!env.isEmpty()) {
        if (env.startsWith(QStringLiteral("~/"))) {
            return QDir::homePath() + env.mid(1);
        }
        return env;
    }
#if defined(Q_OS_MACOS)
    const QString sharedMacDir = QStringLiteral("/Volumes/Crucial X6/ssh-storage/screenshots");
    if (QFileInfo::exists(QStringLiteral("/Volumes/Crucial X6/ssh-storage"))) {
        return sharedMacDir;
    }
    const QString homeSshDir = QDir::homePath() + QStringLiteral("/ssh-storage");
    if (QFileInfo::exists(homeSshDir)) {
        return homeSshDir + QStringLiteral("/screenshots");
    }
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    return (pictures.isEmpty() ? QDir::homePath() : pictures) + QStringLiteral("/Screenshots");
#elif defined(Q_OS_WIN)
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    return (pictures.isEmpty() ? QDir::homePath() : pictures) + QStringLiteral("/Screenshots");
#else
    return QDir::homePath() + QStringLiteral("/ssh-storage/screenshots");
#endif
}

QString nextScreenshotPath(const QString &directory, const QDateTime &now) {
    const QString stamp = now.toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QDir dir(directory);
    const QString base = dir.filePath(QStringLiteral("gipin-%1.png").arg(stamp));
    if (!QFileInfo::exists(base)) {
        return base;
    }
    for (int counter = 2;; ++counter) {
        const QString candidate = dir.filePath(QStringLiteral("gipin-%1-%2.png").arg(stamp).arg(counter));
        if (!QFileInfo::exists(candidate)) {
            return candidate;
        }
    }
}

QPixmap cropPixmapForLogicalRect(
    const QImage &fullImage,
    const QRect &localSelection,
    const QSize &overlaySize) {
    if (fullImage.isNull() || overlaySize.width() <= 0 || overlaySize.height() <= 0) {
        return {};
    }

    const double scaleX = static_cast<double>(fullImage.width()) / overlaySize.width();
    const double scaleY = static_cast<double>(fullImage.height()) / overlaySize.height();

    const int pxX = std::max(0, static_cast<int>(std::lround(localSelection.x() * scaleX)));
    const int pxY = std::max(0, static_cast<int>(std::lround(localSelection.y() * scaleY)));
    int pxW = std::max(1, static_cast<int>(std::lround(localSelection.width() * scaleX)));
    int pxH = std::max(1, static_cast<int>(std::lround(localSelection.height() * scaleY)));

    pxW = std::min(pxW, std::max(1, fullImage.width() - pxX));
    pxH = std::min(pxH, std::max(1, fullImage.height() - pxY));

    QPixmap cropped = QPixmap::fromImage(fullImage.copy(QRect(pxX, pxY, pxW, pxH)));
    const double dpr = fullImage.devicePixelRatio() > 0.0 ? fullImage.devicePixelRatio() : 1.0;
    cropped.setDevicePixelRatio(dpr);
    return cropped;
}

QImage buildQImageFromKWinRaw(
    const QByteArray &rawBytes,
    const QVariantMap &metadata,
    double fallbackDpr) {
    const int width = metadata.value(QStringLiteral("width")).toInt();
    const int height = metadata.value(QStringLiteral("height")).toInt();
    const int stride = metadata.value(QStringLiteral("stride")).toInt();
    const int fmtCode = metadata.value(QStringLiteral("format")).toInt();
    const double scale = metadata.contains(QStringLiteral("scale"))
                             ? metadata.value(QStringLiteral("scale")).toDouble()
                             : fallbackDpr;

    if (width <= 0 || height <= 0 || stride <= 0) {
        return {};
    }
    const qsizetype requiredBytes = static_cast<qsizetype>(stride) * static_cast<qsizetype>(height);
    if (rawBytes.size() < requiredBytes) {
        return {};
    }
    if (fmtCode <= static_cast<int>(QImage::Format_Invalid) ||
        fmtCode >= static_cast<int>(QImage::NImageFormats)) {
        return {};
    }

    const auto qformat = static_cast<QImage::Format>(fmtCode);
    // Keep buffer owned by QImage via custom cleanup so no extra 33MB copy happens.
    auto *heapCopy = new QByteArray(rawBytes);
    QImage image(
        reinterpret_cast<const uchar *>(heapCopy->constData()),
        width,
        height,
        stride,
        qformat,
        [](void *info) { delete static_cast<QByteArray *>(info); },
        heapCopy);
    if (image.isNull()) {
        delete heapCopy;
        return {};
    }
    if (scale > 0.0) {
        image.setDevicePixelRatio(scale);
    }
    return image;
}

ScreenCaptureResult captureActiveScreenViaKWinDBus(double fallbackDpr) {
#if !defined(GIPIN_HAVE_DBUS)
    Q_UNUSED(fallbackDpr);
    return {};
#else
    int pipeFds[2] = {-1, -1};
    if (::pipe(pipeFds) != 0) {
        return {};
    }

    QByteArray rawBuffer;
    rawBuffer.reserve(34 * 1024 * 1024);

    std::thread reader([readFd = pipeFds[0], &rawBuffer]() {
        char chunk[512 * 1024];
        for (;;) {
            const ssize_t n = ::read(readFd, chunk, sizeof(chunk));
            if (n > 0) {
                rawBuffer.append(chunk, static_cast<qsizetype>(n));
            } else if (n == 0) {
                break;
            } else if (errno != EINTR) {
                break;
            }
        }
        ::close(readFd);
    });

    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/org/kde/KWin/ScreenShot2"),
        QStringLiteral("org.kde.KWin.ScreenShot2"),
        QStringLiteral("CaptureActiveScreen"));

    QVariantMap options;
    options.insert(QStringLiteral("include-cursor"), false);
    options.insert(QStringLiteral("native-resolution"), true);
    QDBusUnixFileDescriptor dbusWriteFd(pipeFds[1]);
    ::close(pipeFds[1]);

    call << options << QVariant::fromValue(dbusWriteFd);

    QDBusMessage reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 3000);
    // Drop our duplicate FD inside the message before joining reader so EOF arrives.
    call = QDBusMessage();
    dbusWriteFd = QDBusUnixFileDescriptor();
    reader.join();

    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return {};
    }

    QVariantMap meta;
    const QVariant &firstArg = reply.arguments().first();
    if (firstArg.canConvert<QDBusArgument>()) {
        firstArg.value<QDBusArgument>() >> meta;
    } else {
        meta = firstArg.toMap();
    }
    QImage image = buildQImageFromKWinRaw(rawBuffer, meta, fallbackDpr);
    if (image.isNull()) {
        return {};
    }
    return {std::move(image), meta.value(QStringLiteral("screen")).toString()};
#endif
}

ScreenCaptureResult captureCurrentScreen(double fallbackDpr, QScreen *targetScreen) {
#if defined(Q_OS_WIN)
    QScreen *scr = targetScreen ? targetScreen : QGuiApplication::screenAt(QCursor::pos());
    if (!scr) {
        scr = QGuiApplication::primaryScreen();
    }
    if (!scr) {
        return {};
    }
    const QPixmap pm = scr->grabWindow(0);
    if (pm.isNull()) {
        return {};
    }
    QImage image = pm.toImage();
    const double dpr = pm.devicePixelRatio() > 0.0
                           ? pm.devicePixelRatio()
                           : (scr->devicePixelRatio() > 0.0 ? scr->devicePixelRatio() : fallbackDpr);
    if (dpr > 0.0) {
        image.setDevicePixelRatio(dpr);
    }
    return {std::move(image), scr->name()};
#elif defined(Q_OS_MACOS)
    QScreen *scr = targetScreen ? targetScreen : QGuiApplication::screenAt(QCursor::pos());
    if (!scr) {
        scr = QGuiApplication::primaryScreen();
    }
    QTemporaryDir tempDir(QDir::tempPath() + QStringLiteral("/gipin-XXXXXX"));
    if (!tempDir.isValid()) {
        return {};
    }
    const QString program = QStandardPaths::findExecutable(QStringLiteral("screencapture"));
    if (program.isEmpty()) {
        return {};
    }
    auto runCapture = [&](const QStringList &args, const QString &filePath) -> QImage {
        QProcess proc;
        proc.start(program, args);
        if (!proc.waitForFinished(10000) || proc.exitCode() != 0) {
            return {};
        }
        return QImage(filePath);
    };

    QImage image;
    if (scr) {
        const QRect g = scr->geometry();
        const QString rectArg = QStringLiteral("%1,%2,%3,%4").arg(g.x()).arg(g.y()).arg(g.width()).arg(g.height());
        const QString bmpPath = tempDir.filePath(QStringLiteral("screen.bmp"));
        image = runCapture(
            {QStringLiteral("-x"), QStringLiteral("-t"), QStringLiteral("bmp"),
             QStringLiteral("-R"), rectArg, bmpPath},
            bmpPath);
        if (image.isNull()) {
            const QString pngPath = tempDir.filePath(QStringLiteral("screen.png"));
            image = runCapture({QStringLiteral("-x"), QStringLiteral("-R"), rectArg, pngPath}, pngPath);
        }
    }
    if (image.isNull()) {
        const QString pngPath = tempDir.filePath(QStringLiteral("screen-main.png"));
        image = runCapture({QStringLiteral("-x"), QStringLiteral("-m"), pngPath}, pngPath);
    }
    if (image.isNull()) {
        return {};
    }
    const double dpr = (scr && scr->devicePixelRatio() > 0.0) ? scr->devicePixelRatio() : fallbackDpr;
    if (dpr > 0.0) {
        image.setDevicePixelRatio(dpr);
    }
    return {std::move(image), scr ? scr->name() : QString()};
#else
    Q_UNUSED(targetScreen);
#if defined(GIPIN_HAVE_DBUS)
    {
        auto result = captureActiveScreenViaKWinDBus(fallbackDpr);
        if (!result.image.isNull()) {
            return result;
        }
    }
#endif

    QTemporaryDir tempDir(QDir::tempPath() + QStringLiteral("/gipin-XXXXXX"));
    if (!tempDir.isValid()) {
        return {};
    }
    const QString outPath = tempDir.filePath(QStringLiteral("screen.png"));

    QString program = QStandardPaths::findExecutable(QStringLiteral("spectacle"));
    QStringList args;
    if (!program.isEmpty()) {
        args = {
            QStringLiteral("--desktopfile"), QStringLiteral("org.kde.spectacle"),
            QStringLiteral("--background"),
            QStringLiteral("--current"),
            QStringLiteral("--nonotify"),
            QStringLiteral("--output"), outPath,
        };
    } else {
        program = QStandardPaths::findExecutable(QStringLiteral("grim"));
        if (!program.isEmpty()) {
            args = {outPath};
        }
    }
    if (program.isEmpty()) {
        return {};
    }

    QProcess proc;
    proc.start(program, args);
    if (!proc.waitForFinished(10000) || proc.exitCode() != 0) {
        return {};
    }

    QImage image(outPath);
    if (image.isNull()) {
        return {};
    }
    if (fallbackDpr > 0.0) {
        image.setDevicePixelRatio(fallbackDpr);
    }
    return {std::move(image), {}};
#endif
}

ActiveWindowTarget captureActiveWindowTarget(double fallbackDpr, QScreen *targetScreen) {
#if defined(Q_OS_WIN)
    Q_UNUSED(fallbackDpr);
    HWND hwnd = GetForegroundWindow();
    if (!hwnd || !IsWindowVisible(hwnd) || IsIconic(hwnd)) {
        return {};
    }
    DWORD ownerPid = 0;
    GetWindowThreadProcessId(hwnd, &ownerPid);
    if (ownerPid == GetCurrentProcessId()) {
        return {};
    }

    RECT rc{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rc, sizeof(rc)))) {
        if (!GetWindowRect(hwnd, &rc)) {
            return {};
        }
    }
    const int physW = rc.right - rc.left;
    const int physH = rc.bottom - rc.top;
    if (physW < 32 || physH < 32) {
        return {};
    }

    QScreen *scr = targetScreen ? targetScreen : QGuiApplication::screenAt(QCursor::pos());
    if (!scr) {
        scr = QGuiApplication::primaryScreen();
    }
    if (!scr) {
        return {};
    }

    const QRect scrGeom = scr->geometry();
    HMONITOR hmon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (hmon && GetMonitorInfoW(hmon, &mi)) {
        const int monPhysW = mi.rcMonitor.right - mi.rcMonitor.left;
        const int monPhysH = mi.rcMonitor.bottom - mi.rcMonitor.top;
        if (monPhysW > 0 && monPhysH > 0 && scrGeom.width() > 0 && scrGeom.height() > 0) {
            const double scaleX = static_cast<double>(monPhysW) / scrGeom.width();
            const double scaleY = static_cast<double>(monPhysH) / scrGeom.height();
            const int lx = scrGeom.x() + static_cast<int>(std::lround((rc.left - mi.rcMonitor.left) / scaleX));
            const int ly = scrGeom.y() + static_cast<int>(std::lround((rc.top - mi.rcMonitor.top) / scaleY));
            const int lw = std::max(1, static_cast<int>(std::lround(physW / scaleX)));
            const int lh = std::max(1, static_cast<int>(std::lround(physH / scaleY)));
            return {QRect(lx, ly, lw, lh), {}};
        }
    }

    const double dpr = scr->devicePixelRatio() > 0.0 ? scr->devicePixelRatio() : 1.0;
    return {
        QRect(
            static_cast<int>(std::lround(rc.left / dpr)),
            static_cast<int>(std::lround(rc.top / dpr)),
            std::max(1, static_cast<int>(std::lround(physW / dpr))),
            std::max(1, static_cast<int>(std::lround(physH / dpr)))),
        {}};
#elif defined(Q_OS_MACOS)
    Q_UNUSED(fallbackDpr);
    Q_UNUSED(targetScreen);
    return {queryMacActiveWindowRect(), {}};
#elif defined(GIPIN_HAVE_DBUS)
    Q_UNUSED(targetScreen);
    int pipeFds[2] = {-1, -1};
    if (::pipe(pipeFds) != 0) {
        return {};
    }

    QByteArray rawBuffer;
    rawBuffer.reserve(16 * 1024 * 1024);

    std::thread reader([readFd = pipeFds[0], &rawBuffer]() {
        char chunk[512 * 1024];
        for (;;) {
            const ssize_t n = ::read(readFd, chunk, sizeof(chunk));
            if (n > 0) {
                rawBuffer.append(chunk, static_cast<qsizetype>(n));
            } else if (n == 0) {
                break;
            } else if (errno != EINTR) {
                break;
            }
        }
        ::close(readFd);
    });

    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/org/kde/KWin/ScreenShot2"),
        QStringLiteral("org.kde.KWin.ScreenShot2"),
        QStringLiteral("CaptureActiveWindow"));

    QVariantMap options;
    options.insert(QStringLiteral("include-decoration"), true);
    options.insert(QStringLiteral("include-cursor"), false);
    options.insert(QStringLiteral("native-resolution"), true);
    QDBusUnixFileDescriptor dbusWriteFd(pipeFds[1]);
    ::close(pipeFds[1]);

    call << options << QVariant::fromValue(dbusWriteFd);

    QDBusMessage reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 3000);
    call = QDBusMessage();
    dbusWriteFd = QDBusUnixFileDescriptor();
    reader.join();

    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return {};
    }

    QVariantMap meta;
    const QVariant &firstArg = reply.arguments().first();
    if (firstArg.canConvert<QDBusArgument>()) {
        firstArg.value<QDBusArgument>() >> meta;
    } else {
        meta = firstArg.toMap();
    }
    QImage image = buildQImageFromKWinRaw(rawBuffer, meta, fallbackDpr);
    if (image.isNull()) {
        return {};
    }
    return {std::nullopt, std::move(image)};
#else
    Q_UNUSED(fallbackDpr);
    Q_UNUSED(targetScreen);
    return {};
#endif
}

QByteArray pixmapToPngBytes(const QPixmap &pixmap) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly)) {
        return {};
    }
    if (!pixmap.save(&buffer, "PNG")) {
        return {};
    }
    return bytes;
}

bool copyPixmapToClipboard(const QPixmap &pixmap) {
    const QByteArray pngBytes = pixmapToPngBytes(pixmap);
    if (pngBytes.isEmpty()) {
        return false;
    }

#if defined(Q_OS_LINUX)
    if (!qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
        const QString wlCopy = QStandardPaths::findExecutable(QStringLiteral("wl-copy"));
        if (!wlCopy.isEmpty()) {
            QProcess proc;
            proc.setStandardOutputFile(QProcess::nullDevice());
            proc.setStandardErrorFile(QProcess::nullDevice());
            proc.start(wlCopy, {QStringLiteral("--type"), QStringLiteral("image/png")});
            if (proc.waitForStarted(1500)) {
                proc.write(pngBytes);
                proc.closeWriteChannel();
                if (proc.waitForFinished(3000) && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
                    return true;
                }
            }
        }
    }
#endif

    if (QClipboard *clipboard = QApplication::clipboard()) {
        auto *mime = new QMimeData();
        mime->setData(QStringLiteral("image/png"), pngBytes);
        mime->setImageData(pixmap.toImage());
        clipboard->setMimeData(mime);
        return true;
    }
    return false;
}

QIcon makeVectorIcon(const QString &kind, int size, const QColor &color) {
    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);

    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    if (kind == QLatin1String("copy")) {
        painter.drawRoundedRect(QRectF(6.0, 5.5, 8.5, 10.0), 1.6, 1.6);
        QPainterPath path;
        path.moveTo(4.5, 12.5);
        path.lineTo(3.5, 12.5);
        path.quadTo(2.5, 12.5, 2.5, 11.5);
        path.lineTo(2.5, 3.5);
        path.quadTo(2.5, 2.5, 3.5, 2.5);
        path.lineTo(10.5, 2.5);
        path.quadTo(11.5, 2.5, 11.5, 3.5);
        painter.drawPath(path);
    } else if (kind == QLatin1String("save")) {
        painter.drawLine(QPointF(9.0, 3.0), QPointF(9.0, 11.2));
        painter.drawLine(QPointF(5.8, 8.2), QPointF(9.0, 11.4));
        painter.drawLine(QPointF(12.2, 8.2), QPointF(9.0, 11.4));
        QPainterPath tray;
        tray.moveTo(3.2, 12.0);
        tray.lineTo(3.2, 14.2);
        tray.quadTo(3.2, 15.2, 4.2, 15.2);
        tray.lineTo(13.8, 15.2);
        tray.quadTo(14.8, 15.2, 14.8, 14.2);
        tray.lineTo(14.8, 12.0);
        painter.drawPath(tray);
    } else if (kind == QLatin1String("check")) {
        painter.setPen(QPen(QColor(110, 231, 183), 2.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawLine(QPointF(4.0, 9.5), QPointF(7.6, 13.0));
        painter.drawLine(QPointF(7.6, 13.0), QPointF(14.2, 5.2));
    }

    painter.end();
    return QIcon(pm);
}

QIcon loadAppIcon() {
    const QString exeDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        exeDir + QStringLiteral("/../icons/%1.svg").arg(QString::fromLatin1(kAppId)),
        exeDir + QStringLiteral("/icons/%1.svg").arg(QString::fromLatin1(kAppId)),
    };
    for (const QString &candidate : candidates) {
        if (QFileInfo::exists(candidate)) {
            return QIcon(candidate);
        }
    }
    return QIcon::fromTheme(QString::fromLatin1(kAppId));
}

void forceActivatePlatformWindow(QWidget *widget) {
    if (!widget) {
        return;
    }
    widget->raise();
    widget->activateWindow();
    widget->setFocus(Qt::ActiveWindowFocusReason);
#if defined(Q_OS_WIN)
    if (QGuiApplication::platformName() != QLatin1String("windows")) {
        return;
    }
    HWND target = reinterpret_cast<HWND>(widget->winId());
    if (!target) {
        return;
    }
    HWND fg = GetForegroundWindow();
    DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    DWORD curThread = GetCurrentThreadId();
    const bool attached = (fgThread != 0 && fgThread != curThread)
                              ? (AttachThreadInput(fgThread, curThread, TRUE) != 0)
                              : false;
    AllowSetForegroundWindow(ASFW_ANY);
    BringWindowToTop(target);
    SetForegroundWindow(target);
    SetActiveWindow(target);
    SetFocus(target);
    if (attached) {
        AttachThreadInput(fgThread, curThread, FALSE);
    }
#endif
}

}  // namespace gipin
