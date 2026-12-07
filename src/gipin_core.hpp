#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <optional>
#include <utility>

class QScreen;
class QWidget;

namespace gipin {

inline constexpr const char *kAppId = "dev.zidell.Gipin";
inline constexpr const char *kAppName = "Gipin";

inline constexpr int kToolbarHeight = 32;
inline constexpr int kResizeMargin = 8;
inline constexpr int kMinWindowWidth = 80;
inline constexpr int kMinImageHeight = 40;
inline constexpr int kMinCropSize = 6;
inline constexpr double kMinOpacity = 0.15;
inline constexpr double kMaxOpacity = 1.0;
inline constexpr double kDefaultOpacity = 1.0;
inline constexpr int kCornerRadius = 7;
inline constexpr int kSnapDelayMs = 90;

inline constexpr double kOpacityPixelDivisor = 420.0;
inline constexpr double kOpacityAngleDivisor = 4000.0;
inline constexpr double kZoomPixelDivisor = 600.0;
inline constexpr double kZoomAngleDivisor = 3200.0;

enum class WheelAction {
    None,
    Opacity,
    Zoom,
};

struct WheelGestureResult {
    WheelAction action = WheelAction::None;
    double value = 0.0;
};

struct ScreenCaptureResult {
    QImage image;
    QString screenName;
};

struct ActiveWindowTarget {
    std::optional<QRect> globalRect;
    QImage capturedImage;

    bool isValid() const {
        return !capturedImage.isNull() || (globalRect.has_value() && globalRect->isValid());
    }
};

double clampOpacity(double value);

Qt::Edges detectResizeEdges(const QPoint &pos, const QRect &rect, int margin = kResizeMargin);
std::optional<Qt::CursorShape> cursorForEdges(Qt::Edges edges);

QSize computeInitialWindowSize(
    const QSize &logicalImageSize,
    const QSize &availableSize,
    int toolbarHeight = kToolbarHeight);

QRect computePinnedWindowGeometry(
    const QRect &selectionGlobalRect,
    const QRect &screenGeometry,
    int toolbarHeight = kToolbarHeight);

QSize computeAspectSnappedSize(
    const QSize &logicalImageSize,
    const QSize &currentSize,
    const std::optional<QSize> &maxSize = std::nullopt,
    int toolbarHeight = kToolbarHeight);

QRect computeTitlebarRect(const QRectF &imageRect, int toolbarHeight = kToolbarHeight);

QRectF computeScaledImageRect(const QSize &imageSize, const QRect &canvasRect);

WheelGestureResult computeWheelGesture(
    const QPoint &pixelDelta,
    const QPoint &angleDelta,
    bool altOrShift = false);

QString formatPlacementTitle(const QRect &geom);
std::optional<QRect> parseGeometryArg(const QString &value);

// 환경변수 GIPIN_SCREENSHOTS_DIR가 있으면 그 값, 없으면 OS 기본 폴더.
QString defaultScreenshotsDir();
// 환경변수·설정 파일을 보지 않는 OS 기본 자동 저장 폴더.
QString osDefaultScreenshotsDir();
QString nextScreenshotPath(
    const QString &directory,
    const QDateTime &now = QDateTime::currentDateTime());

QPixmap cropPixmapForLogicalRect(
    const QImage &fullImage,
    const QRect &localSelection,
    const QSize &overlaySize);

QImage buildQImageFromKWinRaw(
    const QByteArray &rawBytes,
    const QVariantMap &metadata,
    double fallbackDpr = 1.0);

ScreenCaptureResult captureActiveScreenViaKWinDBus(double fallbackDpr = 1.0);
ScreenCaptureResult captureCurrentScreen(double fallbackDpr = 1.0, QScreen *targetScreen = nullptr);
ActiveWindowTarget captureActiveWindowTarget(double fallbackDpr = 1.0, QScreen *targetScreen = nullptr);

QByteArray pixmapToPngBytes(const QPixmap &pixmap);
bool copyPixmapToClipboard(const QPixmap &pixmap);

QIcon loadAppIcon();
void forceActivatePlatformWindow(QWidget *widget);

}  // namespace gipin
