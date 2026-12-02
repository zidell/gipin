#pragma once

#include "gipin_core.hpp"

#include <QIcon>
#include <QLabel>
#include <QPixmap>
#include <QPointF>
#include <QPushButton>
#include <QRect>
#include <QSize>
#include <QSlider>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <optional>

namespace gipin {

class FloatingPinWindow : public QWidget {
    Q_OBJECT

public:
    FloatingPinWindow(
        const QPixmap &pixmap,
        double initialOpacity = kDefaultOpacity,
        const std::optional<QRect> &targetGeometry = std::nullopt,
        const QString &screenshotsDir = defaultScreenshotsDir(),
        QWidget *parent = nullptr);

    double opacityValue() const { return opacity_; }
    void setOpacityValue(double value);
    void adjustOpacity(double delta);

    void resetOriginalSize();
    void scaleBy(double factor);
    void copyToClipboard();
    QString quickSaveToScreenshots();
    void saveImageDialog();

    // Accessors for unit tests
    QWidget *toolbarWidget() const { return toolbar_; }
    QWidget *actionOverlayWidget() const { return actionOverlay_; }
    QPushButton *copyButton() const { return copyBtn_; }
    QPushButton *saveButton() const { return saveBtn_; }
    QSlider *opacitySlider() const { return slider_; }
    void setHoveredForTest(bool hovered);
    void snapWindowToImageAspect();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    QSize computeLogicalImageSize() const;
    void syncZoomScaleFromSize();
    void buildToolbar();
    void buildActionOverlay();
    void applyToolbarStyle();
    void setupShortcuts();
    QRect canvasRect() const;
    void layoutOverlays();
    void flashStatus(const QString &text, int durationMs = 1200);
    void restoreOpacityLabel();
    bool isInteractiveChildAt(const QPoint &pos) const;
    void updateHoverCursor(const QPoint &pos);
    bool beginMoveOrResize(const QPoint &pos, const QPointF &globalPos);

    QPixmap pixmap_;
    QSize logicalImageSize_;
    double opacity_ = kDefaultOpacity;
    QString screenshotsDir_;
    bool hovered_ = false;
    bool snapping_ = false;
    double zoomScale_ = 1.0;

    std::optional<QPointF> manualDragOffset_;
    Qt::Edges manualResizeEdges_;
    std::optional<QPointF> manualResizeOriginPos_;
    std::optional<QRect> manualResizeOriginGeom_;

    QWidget *toolbar_ = nullptr;
    QLabel *grip_ = nullptr;
    QSlider *slider_ = nullptr;
    QLabel *opacityLabel_ = nullptr;
    QPushButton *resetBtn_ = nullptr;
    QPushButton *closeBtn_ = nullptr;

    QWidget *actionOverlay_ = nullptr;
    QPushButton *copyBtn_ = nullptr;
    QPushButton *saveBtn_ = nullptr;
    QIcon copyIcon_;
    QIcon saveIcon_;
    QIcon checkIcon_;

    QTimer statusFlashTimer_;
    QTimer copyFeedbackTimer_;
    QTimer saveFeedbackTimer_;
    QTimer snapTimer_;
};

}  // namespace gipin
