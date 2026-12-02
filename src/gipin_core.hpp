#pragma once

#include <QByteArray>
#include <QColor>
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

inline constexpr int kActionButtonSize = 32;
inline constexpr int kActionButtonGap = 10;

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

QString defaultScreenshotsDir();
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

QIcon makeVectorIcon(const QString &kind, int size = 18, const QColor &color = QColor(245, 248, 255));
QIcon loadAppIcon();
void forceActivatePlatformWindow(QWidget *widget);

}  // namespace gipin
