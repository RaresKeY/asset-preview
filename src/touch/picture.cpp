#include "picture.h"
#include <QMouseEvent>
#include <QPainter>
#include <QTouchEvent>
#include <cmath>

namespace touch {
Picture::Picture(QWidget* parent):QWidget(parent) {
    setAttribute(Qt::WA_AcceptTouchEvents);
    setAccessibleName("Image preview");
}
void Picture::setImage(QImage image) {
    pixels=std::move(image);
    lastTap.invalidate();
    fit();
}
void Picture::fit() {
    scale=1;
    offset={};
    update();
    if (changed) changed();
}
QSizeF Picture::extent() const {
    if (pixels.isNull()) return {};
    return QSizeF(pixels.size()).scaled(size(),Qt::KeepAspectRatio)*scale;
}
void Picture::constrain() {
    const auto size=extent();
    const auto x=qMax(0.,(size.width()-width())/2), y=qMax(0.,(size.height()-height())/2);
    offset={qBound(-x,offset.x(),x),qBound(-y,offset.y(),y)};
}
void Picture::transform(qreal factor,QPointF from,QPointF to) {
    if (!hasImage()) return;
    const QPointF center=QRectF(rect()).center();
    const auto next=qBound(1.,scale*factor,8.);
    offset=to-center-(from-center-offset)*(next/scale);
    const bool resized=scale!=next;
    scale=next;
    constrain();
    update();
    if (resized && changed) changed();
}
void Picture::zoomBy(qreal factor) {
    const auto center=QRectF(rect()).center();
    transform(factor,center,center);
}
void Picture::resizeEvent(QResizeEvent*) { constrain(); }
void Picture::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(),QColor("#111113"));
    if (!hasImage()) return;
    QRectF target(QPointF(),extent());
    target.moveCenter(QRectF(rect()).center()+offset);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(target,pixels);
}
void Picture::mousePressEvent(QMouseEvent* event) { previous=event->position(); }
void Picture::mouseMoveEvent(QMouseEvent* event) {
    if (event->buttons() & Qt::LeftButton) transform(1,previous,event->position());
    previous=event->position();
}
void Picture::mouseDoubleClickEvent(QMouseEvent* event) {
    if (scale>1) fit();
    else transform(2,event->position(),event->position());
}
void Picture::wheelEvent(QWheelEvent* event) {
    transform(std::pow(1.25,event->angleDelta().y()/120.),event->position(),event->position());
    event->accept();
}
bool Picture::event(QEvent* event) {
    if (event->type()==QEvent::TouchCancel) {
        distance=0;
        lastTap.invalidate();
        return true;
    }
    if (event->type()!=QEvent::TouchBegin && event->type()!=QEvent::TouchUpdate && event->type()!=QEvent::TouchEnd)
        return QWidget::event(event);
    const auto& points=static_cast<QTouchEvent*>(event)->points();
    if (points.isEmpty()) return true;
    const auto pos=points.first().position();
    if (event->type()==QEvent::TouchBegin) {
        previous=start=pos;
        distance=0;
        pinched=false;
    }
    if (points.size()>=2) {
        const auto second=points[1].position();
        const auto center=(pos+second)/2;
        const auto span=QLineF(pos,second).length();
        if (distance>1 && span>1) transform(span/distance,previous,center);
        distance=span;
        previous=center;
        pinched=true;
        lastTap.invalidate();
    } else {
        if (!distance && scale>1) transform(1,previous,pos);
        distance=0;
        previous=pos;
    }
    if (event->type()==QEvent::TouchEnd && !pinched) {
        const auto delta=pos-start;
        if (scale==1 && qAbs(delta.x())>56 && qAbs(delta.x())>qAbs(delta.y())*2 && step) {
            lastTap.invalidate();
            step(delta.x()<0?1:-1);
        } else if (delta.manhattanLength()<12) {
            if (lastTap.isValid() && lastTap.elapsed()<360 && (pos-tap).manhattanLength()<32) {
                if (scale>1) fit();
                else transform(2,pos,pos);
                lastTap.invalidate();
            } else {
                lastTap.start();
                tap=pos;
            }
        }
    }
    event->accept();
    return true;
}
}
