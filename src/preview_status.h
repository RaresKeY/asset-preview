#pragma once
#include "native_overlay.h"
#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStatusBar>

// Outside QMainWindow's layout so a temporary message cannot resize the
// viewport, invalidate a fit transform or move the control under the pointer.
class PreviewStatus final : public QStatusBar {
public:
    explicit PreviewStatus(QWidget* body):QStatusBar(body) {
        setSizeGripEnabled(false);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setNativeOverlay(this);
        hide();
        body->installEventFilter(this);
        connect(this,&QStatusBar::messageChanged,this,[this](const QString& message) {
            setAccessibleName(message);
            sync();
        });
    }
    void sync() {
        const auto* body=parentWidget();
        if (currentMessage().isEmpty() || window()->isFullScreen() || body->width()<80 || body->height()<60) {
            hide();
            return;
        }
        const int w=qMin(qMin(body->width()-24,640),fontMetrics().horizontalAdvance(currentMessage())+46);
        const int h=qMin(body->height()-24,qMax(38,fontMetrics().height()+18));
        // Leave the 46 px shelf and its zoom controls visible on short cards too.
        const int bottom=qMin(46+14,body->height()-h-10);
        setGeometry((body->width()-w)/2,body->height()-h-bottom,w,h);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(rect()),11,11);
        setMask(QRegion(clip.toFillPolygon().toPolygon()));
        show();
        raise();
        update();
    }
    void compose(QPainter& painter,QWidget* window) {
        if (!isVisible()) return;
        const auto origin=mapTo(window,QPoint());
        painter.save();
        painter.setClipRegion(mask().translated(origin),Qt::IntersectClip);
        painter.drawPixmap(origin,grab());
        painter.restore();
    }
protected:
    bool eventFilter(QObject* obj,QEvent* event) override {
        if (obj==parentWidget() && event->type()==QEvent::Resize && !currentMessage().isEmpty()) sync();
        return QStatusBar::eventFilter(obj,event);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto pal=palette();
        p.setPen(pal.mid().color());
        p.setBrush(pal.button());
        p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),11,11);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.highlight());
        p.drawEllipse(QPointF(17,height()/2.),3.5,3.5);
        p.setPen(pal.buttonText().color());
        const auto area=rect().adjusted(29,0,-13,0);
        p.drawText(area,Qt::AlignVCenter|Qt::AlignLeading|Qt::TextSingleLine,
                   fontMetrics().elidedText(currentMessage(),Qt::ElideMiddle,area.width()));
    }
};
