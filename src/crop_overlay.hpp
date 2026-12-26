#pragma once

#include "gipin_core.hpp"

#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QWidget>

#include <optional>

namespace gipin {

class CropOverlayWindow : public QWidget {
    Q_OBJECT

public:
    CropOverlayWindow(
        const QImage &screenshot,
        const QRect &screenGeometry,
        const ActiveWindowTarget &activeWindow = {},
        QWidget *parent = nullptr);

    void captureActiveWindow();

signals:
    void regionSelected(const QPixmap &cropped, const QRect &globalSelection);
    void activeWindowSelected(const QPixmap &cropped, const std::optional<QRect> &globalSelection);
    void cancelled();

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QRect selectionRect() const;
    void cancel();

    QImage screenshot_;
    QRect screenGeometry_;
    ActiveWindowTarget activeWindow_;
    std::optional<QPoint> origin_;
    std::optional<QPoint> current_;
    enum class Selection { Idle, Pressed, AwaitingEnd, Ending };
    Selection selection_ = Selection::Idle;
    bool finished_ = false;
};

}  // namespace gipin
