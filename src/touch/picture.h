#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QWidget>
#include <functional>

namespace touch {
class Picture final : public QWidget {
public:
    explicit Picture(QWidget* parent);
    void setImage(QImage image);
    void fit();
    void zoomBy(qreal factor);
    qreal zoom() const { return scale; }
    bool hasImage() const { return !pixels.isNull(); }
    std::function<void(int)> step;
    std::function<void()> changed;
protected:
    bool event(QEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
private:
    void transform(qreal factor,QPointF from,QPointF to);
    void constrain();
    QSizeF extent() const;
    QImage pixels;
    qreal scale=1, distance=0;
    QPointF offset, previous, start, tap;
    bool pinched=false;
    QElapsedTimer lastTap;
};
}
