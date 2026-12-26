#include "crop_overlay.hpp"
#include "gipin_core.hpp"

#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineF>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QShortcut>

#include <algorithm>

namespace gipin {

CropOverlayWindow::CropOverlayWindow(
    const QImage &screenshot,
    const QRect &screenGeometry,
    const ActiveWindowTarget &activeWindow,
    QWidget *parent)
    : QWidget(parent),
      screenshot_(screenshot),
      screenGeometry_(screenGeometry),
      activeWindow_(activeWindow) {
    setWindowTitle(QStringLiteral("%1 Capture").arg(QString::fromLatin1(kAppName)));
    setObjectName(QStringLiteral("GipinCropOverlay"));
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_InputMethodEnabled, false);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);
    setMouseTracking(true);
    setGeometry(screenGeometry_);

    auto *escShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    escShortcut->setContext(Qt::ApplicationShortcut);
    connect(escShortcut, &QShortcut::activated, this, &CropOverlayWindow::cancel);

    auto *spaceShortcut = new QShortcut(QKeySequence(Qt::Key_Space), this);
    spaceShortcut->setContext(Qt::ApplicationShortcut);
    connect(spaceShortcut, &QShortcut::activated, this, &CropOverlayWindow::captureActiveWindow);
}

void CropOverlayWindow::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        cancel();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        captureActiveWindow();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void CropOverlayWindow::captureActiveWindow() {
    if (finished_ || selection_ != Selection::Idle || !activeWindow_.isValid()) {
        return;
    }

    if (!activeWindow_.capturedImage.isNull()) {
        finished_ = true;
        QPixmap pm = QPixmap::fromImage(activeWindow_.capturedImage);
        if (activeWindow_.capturedImage.devicePixelRatio() > 0.0) {
            pm.setDevicePixelRatio(activeWindow_.capturedImage.devicePixelRatio());
        }
        emit activeWindowSelected(pm, activeWindow_.globalRect);
        hide();
        close();
        return;
    }

    if (activeWindow_.globalRect.has_value()) {
        const QRect clippedGlobal = activeWindow_.globalRect->intersected(screenGeometry_);
        if (clippedGlobal.width() < kMinCropSize || clippedGlobal.height() < kMinCropSize) {
            return;
        }
        const QRect localSel = clippedGlobal.translated(-screenGeometry_.topLeft());
        const QPixmap cropped = cropPixmapForLogicalRect(screenshot_, localSel, size());
        if (cropped.isNull()) {
            return;
        }
        finished_ = true;
        emit activeWindowSelected(cropped, clippedGlobal);
        hide();
        close();
    }
}

QRect CropOverlayWindow::selectionRect() const {
    if (!origin_.has_value() || !current_.has_value()) {
        return {};
    }
    return QRect(*origin_, *current_).normalized().intersected(rect());
}

void CropOverlayWindow::cancel() {
    finished_ = true;
    hide();
    emit cancelled();
    close();
}

void CropOverlayWindow::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);

    painter.drawImage(rect(), screenshot_, screenshot_.rect());

    const QRect sel = selectionRect();
    const QColor dimColor(0, 0, 0, 105);

    if (!origin_) {
        painter.fillRect(rect(), dimColor);
        return;
    }

    const QRect full = rect();
    const bool point = sel.width() < 2 || sel.height() < 2;
    QString badgeText;
    if (point) {
        painter.fillRect(rect(), dimColor);
        const QPoint p = *origin_;
        for (const int width : {4, 2}) {
            painter.setPen(QPen(width == 4 ? QColor(20, 24, 31) : QColor(96, 200, 255), width));
            painter.drawLine(p - QPoint(10, 0), p + QPoint(10, 0));
            painter.drawLine(p - QPoint(0, 10), p + QPoint(0, 10));
        }
        const QPoint global = screenGeometry_.topLeft() + p;
        badgeText = QStringLiteral("(%1, %2)").arg(global.x()).arg(global.y());
    } else {
        painter.fillRect(QRect(0, 0, full.width(), sel.top()), dimColor);
        painter.fillRect(QRect(0, sel.bottom() + 1, full.width(), full.height() - sel.bottom() - 1), dimColor);
        painter.fillRect(QRect(0, sel.top(), sel.left(), sel.height()), dimColor);
        painter.fillRect(QRect(sel.right() + 1, sel.top(), full.width() - sel.right() - 1, sel.height()), dimColor);

        painter.setPen(QPen(QColor(96, 165, 250, 240), 1.5));
        painter.drawRect(QRectF(sel).adjusted(0.5, 0.5, -0.5, -0.5));

        badgeText = QStringLiteral("%1 × %2").arg(sel.width()).arg(sel.height());
    }
    const QFont font(QStringLiteral("monospace"), 9);
    painter.setFont(font);
    const QFontMetrics fm = painter.fontMetrics();
    const int tw = fm.horizontalAdvance(badgeText) + 12;
    const int th = fm.height() + 6;
    const int gap = point ? 14 : 6;
    const int bx = std::min(sel.left(), full.width() - tw - 4);
    int by = sel.top() - th - gap;
    if (by < 4) {
        by = std::min(sel.bottom() + gap, full.height() - th - 4);
    }
    const QRect badgeRect(std::max(4, bx), std::max(4, by), tw, th);
    painter.fillRect(badgeRect, QColor(20, 24, 31, 215));
    painter.setPen(QColor(235, 242, 255));
    painter.drawText(badgeRect, Qt::AlignCenter, badgeText);
}

void CropOverlayWindow::mousePressEvent(QMouseEvent *event) {
    if (finished_) {
        return;
    }
    if (event->button() == Qt::RightButton) {
        cancel();
        return;
    }
    if (event->button() == Qt::LeftButton) {
        current_ = event->position().toPoint();
        if (selection_ == Selection::AwaitingEnd) {
            selection_ = Selection::Ending;
        } else {
            selection_ = Selection::Pressed;
            origin_ = current_;
            repaint();
            return;
        }
        update();
    }
}

void CropOverlayWindow::mouseMoveEvent(QMouseEvent *event) {
    if (selection_ == Selection::Idle && (event->buttons() & Qt::LeftButton)) {
        selection_ = Selection::Pressed;
        origin_ = event->position().toPoint();
    }
    if (selection_ != Selection::Idle) {
        current_ = event->position().toPoint();
        update();
    }
}

void CropOverlayWindow::mouseReleaseEvent(QMouseEvent *event) {
    if (finished_ || event->button() != Qt::LeftButton ||
        (selection_ != Selection::Pressed && selection_ != Selection::Ending)) {
        return;
    }
    current_ = event->position().toPoint();
    constexpr int clickTolerance = 5;
    if (selection_ == Selection::Pressed && QLineF(*origin_, *current_).length() <= clickTolerance) {
        selection_ = Selection::AwaitingEnd;
        current_ = origin_;
        update();
        return;
    }
    selection_ = Selection::Idle;
    const QRect sel = selectionRect();
    if (sel.width() < kMinCropSize || sel.height() < kMinCropSize) {
        origin_.reset();
        current_.reset();
        update();
        return;
    }

    const QPixmap cropped = cropPixmapForLogicalRect(screenshot_, sel, size());
    const QRect globalSel(
        screenGeometry_.x() + sel.x(),
        screenGeometry_.y() + sel.y(),
        sel.width(),
        sel.height());
    finished_ = true;
    emit regionSelected(cropped, globalSel);
    hide();
    close();
}

}  // namespace gipin
