#pragma once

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
    CropOverlayWindow(const QImage &screenshot, const QRect &screenGeometry, QWidget *parent = nullptr);

signals:
    void regionSelected(const QPixmap &cropped, const QRect &globalSelection);
    void cancelled();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QRect selectionRect() const;
    void cancel();

    QImage screenshot_;
    QRect screenGeometry_;
    std::optional<QPoint> origin_;
    std::optional<QPoint> current_;
    bool dragging_ = false;
};

}  // namespace gipin
