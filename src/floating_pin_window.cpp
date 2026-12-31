#include "floating_pin_window.hpp"
#if defined(GIPIN_HAVE_DBUS)
#include "kwin_geometry.hpp"
#endif
#if defined(Q_OS_MACOS)
#include "mac_window.hpp"
#endif

#include <QAction>
#include <QColor>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDir>
#include <QEnterEvent>
#include <QEvent>
#include <QFileDialog>
#include <QGraphicsOpacityEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QResizeEvent>
#include <QScreen>
#include <QShortcut>
#include <QShowEvent>
#include <QWheelEvent>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace gipin {

namespace {
constexpr int shadowExtent = 48;

// Compare each axis against the visible pin, excluding the transparent shadow.
bool changedEnough(const QRect &base, const QRect &current) {
    const auto significant = [](int delta, int extent) {
        return 20LL * std::abs(delta) >= std::max(1, extent - 2 * shadowExtent);
    };
    return significant(current.x() - base.x(), base.width()) ||
           significant(current.y() - base.y(), base.height()) ||
           significant(current.width() - base.width(), base.width()) ||
           significant(current.height() - base.height(), base.height());
}

#if defined(GIPIN_HAVE_DBUS)
QRect kwinRect(const QString &geometry) {
    const auto parts = geometry.split(',');
    if (parts.size() != 4) {
        return {};
    }
    return QRect(qRound(parts[0].toDouble()), qRound(parts[1].toDouble()),
                 qRound(parts[2].toDouble()), qRound(parts[3].toDouble()));
}
#endif

constexpr int shadowLayers = 32;
constexpr QSize shadowPadding(2 * shadowExtent, 2 * shadowExtent);

void drawPinShadow(QPainter &painter, const QRect &pin, double opacity) {
    painter.save();
    // Keep the translucent image and toolbar clear of the shadow.
    painter.setClipRegion(QRegion(pin.adjusted(-shadowExtent, -shadowExtent, shadowExtent, shadowExtent))
                          - QRegion(pin));
    painter.setPen(Qt::NoPen);
    painter.setOpacity(opacity);
    // Replace each outer layer so overlapping fills never exceed 50% opacity.
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    for (int i = shadowLayers; i > 0; --i) {
        const qreal spread = qreal(i * shadowExtent) / shadowLayers;
        const qreal radius = spread * 0.8;
        const qreal strength = qreal(shadowLayers + 1 - i) / shadowLayers;
        painter.setBrush(QColor(0, 0, 0, qRound(128 * strength * strength)));
        painter.drawRoundedRect(QRectF(pin).adjusted(-radius, -spread * 0.5, radius, spread), radius, radius);
    }
    painter.setBrush(Qt::NoBrush);
    // A single white outline outside the capture, following the toolbar corners.
    painter.setPen(QPen(QColor(255, 255, 255, 128), 1, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    const QRectF frame = QRectF(pin).adjusted(-0.5, -0.5, 0.5, 0.5);
    constexpr qreal radius = kCornerRadius + 0.5;
    QPainterPath outline(frame.bottomLeft());
    outline.lineTo(frame.left(), frame.top() + radius);
    outline.quadTo(frame.topLeft(), frame.topLeft() + QPointF(radius, 0));
    outline.lineTo(frame.right() - radius, frame.top());
    outline.quadTo(frame.topRight(), frame.topRight() + QPointF(0, radius));
    outline.lineTo(frame.bottomRight());
    outline.closeSubpath();
    painter.drawPath(outline);
    painter.restore();
}
}  // namespace

FloatingPinWindow::FloatingPinWindow(
    const QPixmap &pixmap,
    double initialOpacity,
    const std::optional<QRect> &targetGeometry,
    const QString &screenshotsDir,
    QWidget *parent)
    : QWidget(parent),
      pixmap_(pixmap),
      opacity_(clampOpacity(initialOpacity)),
      screenshotsDir_(screenshotsDir) {
    statusFlashTimer_.setSingleShot(true);
    connect(&statusFlashTimer_, &QTimer::timeout, this, &FloatingPinWindow::restoreOpacityLabel);

    snapTimer_.setSingleShot(true);
    connect(&snapTimer_, &QTimer::timeout, this, &FloatingPinWindow::snapWindowToImageAspect);

    holdTimer_.setSingleShot(true);
    holdTimer_.setTimerType(Qt::PreciseTimer);
    fade_.setDuration(1000);
    fade_.setStartValue(1.0);
    fade_.setEndValue(0.0);
    const auto startFade = [this]() {
        // Wayland does not support setting opacity on the native window.
        if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
            auto *effect = new QGraphicsOpacityEffect(this);
            setGraphicsEffect(effect);
            fade_.setTargetObject(effect);
            fade_.setPropertyName("opacity");
        } else {
            fade_.setTargetObject(this);
            fade_.setPropertyName("windowOpacity");
        }
        fade_.start();
    };
    connect(&holdTimer_, &QTimer::timeout, this, [this, startFade]() { ifUntouched(startFade); });
    connect(&fade_, &QVariantAnimation::finished, this, [this]() { ifUntouched([this]() { close(); }); });

    setObjectName(QStringLiteral("GipinFloatingWindow"));
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_DeleteOnClose, true);
    setAttribute(Qt::WA_InputMethodEnabled, false);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setContentsMargins(shadowExtent, shadowExtent, shadowExtent, shadowExtent);
    setMinimumSize(QSize(kMinWindowWidth, kToolbarHeight + kMinImageHeight) + shadowPadding);

    logicalImageSize_ = computeLogicalImageSize();
    buildToolbar();
    setupShortcuts();

    QScreen *scr = QGuiApplication::screenAt(QCursor::pos());
    if (!scr) {
        scr = QGuiApplication::primaryScreen();
    }
    const QSize avail = scr ? scr->availableGeometry().size() : QSize(1920, 1080);

    if (targetGeometry.has_value() && targetGeometry->isValid()) {
#if defined(Q_OS_LINUX)
        setWindowTitle(formatPlacementTitle(targetGeometry->marginsAdded(contentsMargins())));
        QTimer::singleShot(250, this, [this]() { setWindowTitle(QString::fromLatin1(kAppName)); });
#else
        setWindowTitle(QString::fromLatin1(kAppName));
#endif
        setGeometry(targetGeometry->marginsAdded(contentsMargins()));
    } else {
        setWindowTitle(QString::fromLatin1(kAppName));
        resize(computeInitialWindowSize(logicalImageSize_, avail) + shadowPadding);
    }

    syncZoomScaleFromSize();
    layoutOverlays();
}

QSize FloatingPinWindow::computeLogicalImageSize() const {
    const double dpr = pixmap_.devicePixelRatio() > 0.0 ? pixmap_.devicePixelRatio() : 1.0;
    return QSize(
        std::max(1, static_cast<int>(std::lround(pixmap_.width() / dpr))),
        std::max(1, static_cast<int>(std::lround(pixmap_.height() / dpr))));
}

void FloatingPinWindow::syncZoomScaleFromSize() {
    const int imgW = std::max(1, logicalImageSize_.width());
    const int imgH = std::max(1, logicalImageSize_.height());
    const QRect canvas = canvasRect();
    zoomScale_ = std::min(static_cast<double>(canvas.width()) / imgW, static_cast<double>(canvas.height()) / imgH);
}

void FloatingPinWindow::buildToolbar() {
    toolbar_ = new QWidget(this);
    toolbar_->setObjectName(QStringLiteral("GipinToolbar"));
    toolbar_->setFixedHeight(kToolbarHeight);
    toolbar_->setMouseTracking(true);

    auto *layout = new QHBoxLayout(toolbar_);
    layout->setContentsMargins(9, 4, 7, 4);
    layout->setSpacing(7);

    grip_ = new QLabel(QStringLiteral("⋮⋮"), toolbar_);
    grip_->setObjectName(QStringLiteral("GipinGrip"));
    grip_->setToolTip(QStringLiteral("드래그하여 창 이동"));
    grip_->setMouseTracking(true);
    layout->addWidget(grip_);

    slider_ = new QSlider(Qt::Horizontal, toolbar_);
    slider_->setObjectName(QStringLiteral("GipinOpacitySlider"));
    slider_->setRange(static_cast<int>(std::lround(kMinOpacity * 100.0)),
                      static_cast<int>(std::lround(kMaxOpacity * 100.0)));
    slider_->setValue(static_cast<int>(std::lround(opacity_ * 100.0)));
    slider_->setMinimumWidth(42);
    slider_->setMaximumWidth(160);
    slider_->setToolTip(QStringLiteral("투명도 조절 (좌우 스크롤 또는 15% ~ 100%)"));
    connect(slider_, &QSlider::valueChanged, this, [this](int val) {
        setOpacityValue(static_cast<double>(val) / 100.0);
    });
    layout->addWidget(slider_, 1);

    opacityLabel_ = new QLabel(QStringLiteral("%1%").arg(static_cast<int>(std::lround(opacity_ * 100.0))), toolbar_);
    opacityLabel_->setObjectName(QStringLiteral("GipinOpacityLabel"));
    opacityLabel_->setFixedWidth(38);
    opacityLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    opacityLabel_->setMouseTracking(true);
    layout->addWidget(opacityLabel_);

    resetBtn_ = new QPushButton(QStringLiteral("1:1"), toolbar_);
    resetBtn_->setObjectName(QStringLiteral("GipinButton"));
    resetBtn_->setFixedSize(30, 22);
    resetBtn_->setToolTip(QStringLiteral("원본 크기 복원 (0)"));
    resetBtn_->setFocusPolicy(Qt::NoFocus);
    connect(resetBtn_, &QPushButton::clicked, this, &FloatingPinWindow::resetOriginalSize);
    layout->addWidget(resetBtn_);

    closeBtn_ = new QPushButton(QStringLiteral("×"), toolbar_);
    closeBtn_->setObjectName(QStringLiteral("GipinCloseButton"));
    closeBtn_->setFixedSize(24, 24);
    closeBtn_->setToolTip(QStringLiteral("닫기 (Esc)"));
    closeBtn_->setFocusPolicy(Qt::NoFocus);
    connect(closeBtn_, &QPushButton::clicked, this, &QWidget::close);
    layout->addWidget(closeBtn_);

    applyToolbarStyle();
    toolbar_->installEventFilter(this);
    grip_->installEventFilter(this);
    opacityLabel_->installEventFilter(this);
}

void FloatingPinWindow::applyToolbarStyle() {
    const double barAlpha = hovered_ ? 0.92 : std::max(0.32, opacity_ * 0.85);
    const int bgAlpha = static_cast<int>(std::lround(220.0 * barAlpha));
    const int textAlpha = static_cast<int>(std::lround(240.0 * std::max(0.55, barAlpha)));
    const int subAlpha = static_cast<int>(std::lround(170.0 * std::max(0.45, barAlpha)));

    toolbar_->setStyleSheet(QStringLiteral(R"(
        QWidget#GipinToolbar {
            background-color: rgba(24, 26, 31, %1);
            border: none;
            border-top-left-radius: %2px;
            border-top-right-radius: %2px;
        }
        QLabel#GipinGrip {
            color: rgba(255, 255, 255, %3);
            font-size: 12px;
            padding-right: 1px;
        }
        QLabel#GipinOpacityLabel {
            color: rgba(255, 255, 255, %4);
            font-size: 11px;
            font-family: monospace;
        }
        QSlider#GipinOpacitySlider::groove:horizontal {
            height: 5px;
            background: rgba(255, 255, 255, 65);
            border-radius: 2px;
        }
        QSlider#GipinOpacitySlider::sub-page:horizontal {
            background: rgba(122, 184, 255, 230);
            border-radius: 2px;
        }
        QSlider#GipinOpacitySlider::handle:horizontal {
            background: rgba(245, 248, 255, 245);
            border: 1px solid rgba(20, 24, 30, 180);
            width: 13px;
            height: 13px;
            margin: -4px 0;
            border-radius: 7px;
        }
        QPushButton#GipinButton, QPushButton#GipinCloseButton {
            color: rgba(255, 255, 255, %4);
            background-color: transparent;
            border: none;
            border-radius: 5px;
            font-size: 11px;
            padding: 0;
        }
        QPushButton#GipinButton:hover {
            background-color: rgba(255, 255, 255, 38);
        }
        QPushButton#GipinCloseButton {
            font-size: 15px;
            font-weight: bold;
        }
        QPushButton#GipinCloseButton:hover {
            background-color: rgba(230, 75, 75, 210);
            color: white;
        }
    )")
                                .arg(bgAlpha)
                                .arg(kCornerRadius)
                                .arg(subAlpha)
                                .arg(textAlpha));
}

void FloatingPinWindow::setupShortcuts() {
    auto bind = [this](const QKeySequence &seq, auto fn) {
        auto *sc = new QShortcut(seq, this);
        sc->setContext(Qt::WindowShortcut);
        connect(sc, &QShortcut::activated, this, fn);
    };
    bind(QKeySequence(Qt::Key_Escape), [this]() { close(); });
    const QKeySequence ctrlW(Qt::CTRL | Qt::Key_W);
    bind(ctrlW, [this]() { close(); });
    if (!QKeySequence::keyBindings(QKeySequence::Close).contains(ctrlW)) {
        bind(QKeySequence::Close, [this]() { close(); });
    }
    bind(QKeySequence(QStringLiteral("Q")), [this]() { close(); });
    bind(QKeySequence::Copy, [this]() { copyToClipboard(); });
    bind(QKeySequence::Save, [this]() { saveImageDialog(); });
    bind(QKeySequence(QStringLiteral("0")), [this]() { resetOriginalSize(); });
    bind(QKeySequence(QStringLiteral("1")), [this]() { resetOriginalSize(); });
    bind(QKeySequence(QStringLiteral("+")), [this]() { scaleBy(1.06); });
    bind(QKeySequence(QStringLiteral("=")), [this]() { scaleBy(1.06); });
    bind(QKeySequence(QStringLiteral("-")), [this]() { scaleBy(1.0 / 1.06); });
    bind(QKeySequence(QStringLiteral("[")), [this]() { adjustOpacity(-0.05); });
    bind(QKeySequence(QStringLiteral("]")), [this]() { adjustOpacity(0.05); });
}

QRect FloatingPinWindow::canvasRect() const {
    return contentsRect().adjusted(0, kToolbarHeight, 0, 0);
}

void FloatingPinWindow::layoutOverlays() {
    const QRectF imageRect = computeScaledImageRect(logicalImageSize_, canvasRect());
    const QRect barRect = computeTitlebarRect(imageRect, kToolbarHeight);
    grip_->setVisible(barRect.width() >= 135);
    opacityLabel_->setVisible(barRect.width() >= 170);
    resetBtn_->setVisible(barRect.width() >= 210);
    toolbar_->setGeometry(barRect);
}

void FloatingPinWindow::setOpacityValue(double value) {
    const double clamped = clampOpacity(value);
    if (std::abs(clamped - opacity_) < 1e-5) {
        return;
    }
    opacity_ = clamped;
    const int sliderVal = static_cast<int>(std::lround(opacity_ * 100.0));
    if (slider_->value() != sliderVal) {
        slider_->blockSignals(true);
        slider_->setValue(sliderVal);
        slider_->blockSignals(false);
    }
    if (!statusFlashTimer_.isActive()) {
        opacityLabel_->setText(QStringLiteral("%1%").arg(sliderVal));
    }
    applyToolbarStyle();
    update();
}

void FloatingPinWindow::adjustOpacity(double delta) {
    setOpacityValue(opacity_ + delta);
}

void FloatingPinWindow::flashStatus(const QString &text, int durationMs) {
    opacityLabel_->setText(text);
    statusFlashTimer_.start(durationMs);
}

void FloatingPinWindow::restoreOpacityLabel() {
    opacityLabel_->setText(QStringLiteral("%1%").arg(static_cast<int>(std::lround(opacity_ * 100.0))));
}

void FloatingPinWindow::setHoveredForTest(bool hovered) {
    hovered_ = hovered;
    applyToolbarStyle();
    layoutOverlays();
}

void FloatingPinWindow::snapWindowToImageAspect() {
    if (snapping_) {
        return;
    }
    QScreen *scr = screen() ? screen() : QGuiApplication::primaryScreen();
    const std::optional<QSize> avail = scr ? std::optional<QSize>(scr->availableGeometry().size()) : std::nullopt;
    const QSize snapped = computeAspectSnappedSize(logicalImageSize_, contentsRect().size(), avail) + shadowPadding;
    if (std::abs(snapped.width() - width()) <= 1 && std::abs(snapped.height() - height()) <= 1) {
        syncZoomScaleFromSize();
        return;
    }
    const bool initialSnap = initialGeometry_ && size() == initialGeometry_->size();
    snapping_ = true;
    resize(snapped);
    if (initialSnap && initialGeometry_) {
        initialGeometry_->setSize(size());
    }
    syncZoomScaleFromSize();
    snapping_ = false;
}

void FloatingPinWindow::resetOriginalSize() {
    QScreen *scr = screen() ? screen() : QGuiApplication::primaryScreen();
    const QSize avail = scr ? scr->availableGeometry().size() : QSize(1920, 1080);
    snapping_ = true;
    const QSize original = computeInitialWindowSize(logicalImageSize_, avail) + shadowPadding;
    checkPinGeometry(QRect(geometry().topLeft(), original));
    resize(original);
    syncZoomScaleFromSize();
    snapping_ = false;
}

void FloatingPinWindow::scaleBy(double factor) {
    QScreen *scr = screen() ? screen() : QGuiApplication::primaryScreen();
    const std::optional<QSize> avail = scr ? std::optional<QSize>(scr->availableGeometry().size()) : std::nullopt;
    const int imgW = std::max(1, logicalImageSize_.width());
    const int imgH = std::max(1, logicalImageSize_.height());

    const double minScale = std::max(
        static_cast<double>(kMinWindowWidth) / imgW,
        static_cast<double>(kMinImageHeight) / imgH);
    double maxScale = 8.0;
    if (avail.has_value()) {
        maxScale = std::min(
            static_cast<double>(avail->width()) / imgW,
            static_cast<double>(std::max(kMinImageHeight, avail->height() - kToolbarHeight)) / imgH);
        maxScale = std::max(minScale, maxScale);
    }

    zoomScale_ = std::clamp(zoomScale_ * factor, minScale, maxScale);
    int targetW = std::max(kMinWindowWidth, static_cast<int>(std::lround(imgW * zoomScale_)));
    int targetH = kToolbarHeight + std::max(kMinImageHeight, static_cast<int>(std::lround(imgH * zoomScale_)));
    if (avail.has_value()) {
        targetW = std::min(targetW, avail->width());
        targetH = std::min(targetH, avail->height());
    }
    if (QSize(targetW, targetH) == contentsRect().size()) {
        return;
    }
    snapping_ = true;
    checkPinGeometry(QRect(geometry().topLeft(), QSize(targetW, targetH) + shadowPadding));
    resize(QSize(targetW, targetH) + shadowPadding);
    snapping_ = false;
}

void FloatingPinWindow::copyToClipboard() {
    if (copyPixmapToClipboard(pixmap_)) {
        flashStatus(QStringLiteral("복사"));
    } else {
        flashStatus(QStringLiteral("실패"));
    }
}

QString FloatingPinWindow::quickSaveToScreenshots() {
    QDir dir(screenshotsDir_);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        flashStatus(QStringLiteral("실패"));
        return {};
    }
    const QString dest = nextScreenshotPath(screenshotsDir_);
    if (pixmap_.save(dest, "PNG")) {
        flashStatus(QStringLiteral("저장"));
        return dest;
    }
    flashStatus(QStringLiteral("실패"));
    return {};
}

void FloatingPinWindow::saveImageDialog() {
    QDir(screenshotsDir_).mkpath(QStringLiteral("."));
    const QString defaultPath = nextScreenshotPath(screenshotsDir_);
    const QString path = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("이미지 저장"),
        defaultPath,
        QStringLiteral("PNG 이미지 (*.png);;JPEG 이미지 (*.jpg *.jpeg)"));
    if (!path.isEmpty() && pixmap_.save(path)) {
        flashStatus(QStringLiteral("저장"));
    }
}

bool FloatingPinWindow::eventFilter(QObject *watched, QEvent *event) {
    if (watched == toolbar_ || watched == grip_ || watched == opacityLabel_) {
        const QEvent::Type etype = event->type();
        if (etype == QEvent::MouseMove) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (drag_) {
                mouseMoveEvent(me);
                return true;
            }
            updateHoverCursor(mapFromGlobal(me->globalPosition().toPoint()));
        } else if (etype == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton &&
                beginMoveOrResize(mapFromGlobal(me->globalPosition().toPoint()), me->globalPosition())) {
                return true;
            }
        } else if (etype == QEvent::MouseButtonRelease && drag_) {
            drag_.reset();
            return true;
        } else if (etype == QEvent::MouseButtonDblClick) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                resetOriginalSize();
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void FloatingPinWindow::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
#if defined(Q_OS_MACOS)
    configureMacFloatingWindow(this);
#endif
    if (fadeDelayMs_ > 0 && !kept_ && !holdTimer_.isActive() && fade_.state() == QAbstractAnimation::Stopped) {
        initialGeometry_ = geometry();
        holdTimer_.start(fadeDelayMs_);
        if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
            // KWin may reapply the title geometry after the first aspect snap.
            placing_ = true;
            QTimer::singleShot(500, this, [this]() {
                placing_ = false;
#if defined(GIPIN_HAVE_DBUS)
                queryPinGeometry(this, [this](const QString &geometry) { baselineGeometry_ = kwinRect(geometry); });
#endif
            });
        }
    }
}

void FloatingPinWindow::ifUntouched(std::function<void()> next) {
#if defined(GIPIN_HAVE_DBUS)
    // Wayland 앱은 자기 위치를 모르고 KWin이 옮기면 이벤트도 없으므로 KWin에 직접 묻는다.
    if (!baselineGeometry_.isEmpty()) {
        queryPinGeometry(this, [this, next](const QString &geometry) {
            if (kept_) {
                return;
            }
            const QRect current = kwinRect(geometry);
            if (current.isValid() && changedEnough(baselineGeometry_, current)) {
                keepPin();
            } else {
                next();
            }
        });
        return;
    }
#endif
    next();
}

void FloatingPinWindow::keepPin() {
    if (kept_) {
        return;
    }
    kept_ = true;
    initialGeometry_.reset();
    holdTimer_.stop();
    fade_.stop();
    setGraphicsEffect(nullptr);
    setWindowOpacity(1.0);
}

void FloatingPinWindow::checkPinGeometry(const QRect &current) {
    placing_ = false;
    if (initialGeometry_ && changedEnough(*initialGeometry_, current)) {
        keepPin();
    }
}

void FloatingPinWindow::moveEvent(QMoveEvent *event) {
    QWidget::moveEvent(event);
    if (initialGeometry_ && geometry().topLeft() != initialGeometry_->topLeft()) {
        // Wayland reports (0, 0) when mapping a positioned top-level window.
        // A real Wayland drag is handled by startSystemMove() in mouseMoveEvent.
        if (geometry().topLeft().isNull() &&
            QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
            initialGeometry_->moveTopLeft(QPoint());
            return;
        }
        checkPinGeometry(geometry());
    }
}

void FloatingPinWindow::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    layoutOverlays();
    if (!snapping_) {
        if (initialGeometry_ && size() != initialGeometry_->size()) {
            if (placing_) {
                initialGeometry_->setSize(size());
            } else {
                checkPinGeometry(geometry());
            }
        }
        snapTimer_.start(kSnapDelayMs);
    }
}

void FloatingPinWindow::enterEvent(QEnterEvent *event) {
    QWidget::enterEvent(event);
    hovered_ = true;
    applyToolbarStyle();
    layoutOverlays();
    update();
}

void FloatingPinWindow::leaveEvent(QEvent *event) {
    QWidget::leaveEvent(event);
    hovered_ = false;
    unsetCursor();
    applyToolbarStyle();
    layoutOverlays();
    update();
}

void FloatingPinWindow::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRect canvas = canvasRect();
    if (canvas.height() <= 0 || canvas.width() <= 0) {
        return;
    }

    const QRectF targetRect = computeScaledImageRect(logicalImageSize_, canvas);
    if (targetRect.isEmpty()) {
        return;
    }

    drawPinShadow(painter, toolbar_->geometry().united(targetRect.toRect()), opacity_);
    painter.save();
    painter.setOpacity(opacity_);
    painter.drawPixmap(targetRect, pixmap_, QRectF(pixmap_.rect()));
    painter.restore();

}

bool FloatingPinWindow::isInteractiveChildAt(const QPoint &pos) const {
    QWidget *child = childAt(pos);
    return qobject_cast<QSlider *>(child) != nullptr || qobject_cast<QPushButton *>(child) != nullptr;
}

void FloatingPinWindow::updateHoverCursor(const QPoint &pos) {
    if (isInteractiveChildAt(pos)) {
        unsetCursor();
        return;
    }
    const Qt::Edges edges = detectResizeEdges(pos, rect(), kResizeMargin + shadowExtent);
    if (const auto shape = cursorForEdges(edges); shape.has_value()) {
        setCursor(*shape);
    } else {
        setCursor(Qt::OpenHandCursor);
    }
}

bool FloatingPinWindow::beginMoveOrResize(const QPoint &pos, const QPointF &globalPos) {
    if (isInteractiveChildAt(pos)) {
        return false;
    }

    drag_ = Drag{globalPos, geometry(), detectResizeEdges(pos, rect(), kResizeMargin + shadowExtent)};
    return true;
}

void FloatingPinWindow::mouseMoveEvent(QMouseEvent *event) {
    if (!(event->buttons() & Qt::LeftButton)) {
        drag_.reset();
    }
    if (drag_) {
        const QPoint delta = (event->globalPosition() - drag_->press).toPoint();
        const auto edges = drag_->edges;
        if (!drag_->manual) {
            if (delta.isNull()) {
                return;
            }
            bool untrackedMove = !edges && initialGeometry_ &&
                                 QGuiApplication::platformName().startsWith(QStringLiteral("wayland"));
#if defined(GIPIN_HAVE_DBUS)
            untrackedMove = untrackedMove && baselineGeometry_.isEmpty();
#endif
            // Without a KWin baseline, distance is unknowable after startSystemMove().
            if (untrackedMove &&
                !changedEnough(*initialGeometry_, drag_->geometry.translated(delta))) {
                return;
            }
            placing_ = false;
            drag_->manual = true;
            QWindow *handle = windowHandle();
            if (handle && (edges ? handle->startSystemResize(edges) : handle->startSystemMove())) {
                // Wayland does not expose global positions for top-level windows.
                if (untrackedMove) {
                    keepPin();
                }
                drag_.reset();
                return;
            }
            if (!drag_) {
                return;
            }
        }
        QRect geom = drag_->geometry;
        if (!edges) {
            setCursor(Qt::ClosedHandCursor);
            move(geom.topLeft() + delta);
            return;
        }
        if (edges.testFlag(Qt::LeftEdge)) {
            geom.setLeft(std::min(geom.right() - minimumWidth() + 1, geom.left() + delta.x()));
        }
        if (edges.testFlag(Qt::RightEdge)) {
            geom.setRight(std::max(geom.left() + minimumWidth() - 1, geom.right() + delta.x()));
        }
        if (edges.testFlag(Qt::TopEdge)) {
            geom.setTop(std::min(geom.bottom() - minimumHeight() + 1, geom.top() + delta.y()));
        }
        if (edges.testFlag(Qt::BottomEdge)) {
            geom.setBottom(std::max(geom.top() + minimumHeight() - 1, geom.bottom() + delta.y()));
        }
        setGeometry(geom);
        return;
    }
    updateHoverCursor(event->position().toPoint());
}

void FloatingPinWindow::mousePressEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (beginMoveOrResize(event->position().toPoint(), event->globalPosition())) {
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void FloatingPinWindow::mouseReleaseEvent(QMouseEvent *event) {
    drag_.reset();
    QWidget::mouseReleaseEvent(event);
}

void FloatingPinWindow::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && !isInteractiveChildAt(event->position().toPoint())) {
        resetOriginalSize();
        event->accept();
    }
}

void FloatingPinWindow::wheelEvent(QWheelEvent *event) {
    const bool altOrShift = (event->modifiers() & (Qt::AltModifier | Qt::ShiftModifier)) != 0;
    const WheelGestureResult gesture = computeWheelGesture(
        event->pixelDelta(),
        event->angleDelta(),
        altOrShift);
    if (gesture.action == WheelAction::Opacity) {
        adjustOpacity(gesture.value);
        event->accept();
    } else if (gesture.action == WheelAction::Zoom) {
        scaleBy(gesture.value);
        event->accept();
    }
}

void FloatingPinWindow::contextMenuEvent(QContextMenuEvent *event) {
    QMenu menu(this);
#if defined(Q_OS_MACOS)
    connect(menu.addAction(QStringLiteral("클립보드에 복사 (⌘C)")), &QAction::triggered,
            this, &FloatingPinWindow::copyToClipboard);
    connect(menu.addAction(QStringLiteral("screenshots 폴더에 바로 저장")), &QAction::triggered,
            this, &FloatingPinWindow::quickSaveToScreenshots);
    connect(menu.addAction(QStringLiteral("다른 이름으로 저장… (⌘S)")), &QAction::triggered,
            this, &FloatingPinWindow::saveImageDialog);
#else
    connect(menu.addAction(QStringLiteral("클립보드에 복사 (Ctrl+C)")), &QAction::triggered,
            this, &FloatingPinWindow::copyToClipboard);
    connect(menu.addAction(QStringLiteral("screenshots 폴더에 바로 저장")), &QAction::triggered,
            this, &FloatingPinWindow::quickSaveToScreenshots);
    connect(menu.addAction(QStringLiteral("다른 이름으로 저장… (Ctrl+S)")), &QAction::triggered,
            this, &FloatingPinWindow::saveImageDialog);
#endif
    connect(menu.addAction(QStringLiteral("원본 크기로 복원 (1:1)")), &QAction::triggered,
            this, &FloatingPinWindow::resetOriginalSize);
    menu.addSeparator();
    connect(menu.addAction(QStringLiteral("닫기 (Esc)")), &QAction::triggered,
            this, &QWidget::close);
    menu.exec(event->globalPos());
}

}  // namespace gipin
