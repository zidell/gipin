#pragma once

#include "gipin_core.hpp"

#include <QLabel>
#include <QPixmap>
#include <QPointF>
#include <QPushButton>
#include <QRect>
#include <QSize>
#include <QSlider>
#include <QString>
#include <QTimer>
#include <QPropertyAnimation>
#include <QWidget>

#include <functional>
#include <optional>

namespace gipin {

class FloatingPinWindow : public QWidget {
    Q_OBJECT

public:
    // 0 이하면 자동으로 사라지지 않는다. show() 전에 부른다.
    void setFadeDelayMs(int milliseconds) { fadeDelayMs_ = milliseconds; }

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
    QSlider *opacitySlider() const { return slider_; }
    void setHoveredForTest(bool hovered);
    void snapWindowToImageAspect();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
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
    void applyToolbarStyle();
    void setupShortcuts();
    QRect canvasRect() const;
    void layoutOverlays();
    void flashStatus(const QString &text, int durationMs = 1200);
    void restoreOpacityLabel();
    bool isInteractiveChildAt(const QPoint &pos) const;
    void updateHoverCursor(const QPoint &pos);
    bool beginMoveOrResize(const QPoint &pos, const QPointF &globalPos);
    void keepPin();
    void checkPinGeometry(const QRect &current);
    // 초기 배치 대비 이동·크기 변화가 5% 미만일 때만 next를 실행한다.
    void ifUntouched(std::function<void()> next);

    QPixmap pixmap_;
    QSize logicalImageSize_;
    double opacity_ = kDefaultOpacity;
    QString screenshotsDir_;
    bool hovered_ = false;
    bool snapping_ = false;
    double zoomScale_ = 1.0;

    struct Drag {
        QPointF press;
        QRect geometry;
        Qt::Edges edges;
        bool manual = false;
    };
    std::optional<Drag> drag_;

    QWidget *toolbar_ = nullptr;
    QLabel *grip_ = nullptr;
    QSlider *slider_ = nullptr;
    QLabel *opacityLabel_ = nullptr;
    QPushButton *resetBtn_ = nullptr;
    QPushButton *closeBtn_ = nullptr;

    QTimer statusFlashTimer_;
    QTimer snapTimer_;
    QTimer holdTimer_;
    QPropertyAnimation fade_;
    bool kept_ = false;
    int fadeDelayMs_ = 2000;
    std::optional<QRect> initialGeometry_;
    bool placing_ = false;
#if defined(GIPIN_HAVE_DBUS)
    QRect baselineGeometry_;
#endif
};

}  // namespace gipin
