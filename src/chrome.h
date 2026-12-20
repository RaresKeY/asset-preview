#pragma once
#include <QApplication>
#include <QCheckBox>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>

namespace Chrome {
enum class Symbol { Sidebar, Back, Forward, Open, Reference, Agent, Bell, Search, Close, More, Fit, Reset, Gallery, Stack, Up, Down, Folder, File, Grid, Single, Menu, Spark, Inbox, Large, Small, Navigate, Settings, Info, ZoomIn, ZoomOut, Desktop };

// Draw toolbar artwork at the target device scale, including disabled and
// checked states, independently of which desktop icon set is installed.
class Glyph final : public QIconEngine {
    Symbol symbol;
    bool overlay;
    QIcon source;
public:
    explicit Glyph(Symbol s,bool darkOverlay=false):symbol(s),overlay(darkOverlay) {}
    explicit Glyph(const QIcon& icon):symbol(Symbol::Desktop),overlay(false),source(icon) {}
    QIconEngine* clone() const override { return new Glyph(*this); }
    void paint(QPainter* p,const QRect& rect,QIcon::Mode mode,QIcon::State state) override {
        const auto pal=QApplication::palette();
        auto ink=pal.color(state==QIcon::On?QPalette::Link:QPalette::ButtonText);
        if(symbol==Symbol::Open)ink=pal.color(QPalette::HighlightedText);
        if(mode==QIcon::Selected)ink=pal.color(QPalette::HighlightedText);
        if(overlay)ink=QColor("#fafafa");
        if(mode==QIcon::Disabled)ink=overlay?QColor("#88888e"):pal.color(QPalette::Disabled,QPalette::ButtonText);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->translate(rect.topLeft()); p->scale(rect.width()/20.,rect.height()/20.);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(ink,1.7,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        switch(symbol) {
        case Symbol::Desktop: {
            QPixmap glyph=source.pixmap({20,20},2.);
            if(!glyph.isNull()) {
                QPainter tint(&glyph);
                tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                tint.fillRect(glyph.rect(),ink);
                tint.end();
                p->setRenderHint(QPainter::SmoothPixmapTransform);
                p->drawPixmap(QRect(0,0,20,20),glyph);
            }
            break;
        }
        case Symbol::Navigate:
            p->drawLine(2,10,17,10);
            p->drawPolyline(QPolygon{{11,4},{17,10},{11,16}}); break;
        case Symbol::Settings:
            p->drawLine(2,6,5,6); p->drawEllipse(QRectF(5,3.5,5,5)); p->drawLine(10,6,18,6);
            p->drawLine(2,14,10,14); p->drawEllipse(QRectF(10,11.5,5,5)); p->drawLine(15,14,18,14); break;
        case Symbol::Info:
            p->drawEllipse(QRectF(2,2,16,16)); p->drawPoint(10,6); p->drawLine(10,9,10,14); break;
        case Symbol::Sidebar:
            p->drawRoundedRect(QRectF(1.5,3,17,14),2.5,2.5); p->drawLine(7,3,7,17); break;
        case Symbol::Back: p->drawPolyline(QPolygon{{12,4},{6,10},{12,16}}); break;
        case Symbol::Forward: p->drawPolyline(QPolygon{{8,4},{14,10},{8,16}}); break;
        case Symbol::Up: p->drawPolyline(QPolygon{{4,13},{10,7},{16,13}}); break;
        case Symbol::Down: p->drawPolyline(QPolygon{{4,7},{10,13},{16,7}}); break;
        case Symbol::Folder:
            p->drawPolygon(QPolygon{{2,4},{8,4},{10,6},{18,6},{18,16},{2,16}});
            p->drawLine(2,9,18,9); break;
        case Symbol::File:
            p->drawPolygon(QPolygon{{4,2},{11,2},{16,7},{16,18},{4,18}});
            p->drawPolyline(QPolygon{{11,2},{11,7},{16,7}});
            p->drawLine(7,11,13,11); p->drawLine(7,14,11,14); break;
        case Symbol::Open:
            p->drawLine(3,10,17,10); p->drawLine(10,3,10,17); break;
        case Symbol::Reference:
            p->drawRoundedRect(QRectF(2,4,16,13),2,2);
            p->drawPolyline(QPolygon{{3,14},{7,10},{10,13},{14,9},{18,13}});
            p->drawEllipse(QPointF(7,7.5),.7,.7); break;
        case Symbol::Agent:
            p->drawPolygon(QPolygon{{2,3},{18,3},{18,14},{10,14},{5,18},{5,14},{2,14}});
            p->drawLine(6,8,14,8); break;
        case Symbol::Bell: {
            QPainterPath bell({2.5,14});
            bell.cubicTo(7,9,2,4,10,3); bell.cubicTo(18,4,13,9,17.5,14);
            bell.closeSubpath(); p->drawPath(bell); p->drawLine(9,17,11,17); break;
        }
        case Symbol::Search: p->drawEllipse(QPointF(8.3,8.3),5.8,5.8); p->drawLine(13,13,18,18); break;
        case Symbol::Close: p->drawLine(5,5,15,15); p->drawLine(15,5,5,15); break;
        case Symbol::More:
            p->setPen(Qt::NoPen); p->setBrush(ink);
            for(int x:{3,10,17})p->drawEllipse(QPointF(x,10),1.6,1.6);
            break;
        case Symbol::Fit:
            for(int i=0;i<4;++i) {
                p->drawPolyline(QPolygon{{3,7},{3,3},{7,3}});
                p->translate(20,0); p->rotate(90);
            }
            break;
        case Symbol::Reset:
            p->drawArc(QRect(3,3,14,14),140*16,284*16);
            p->drawPolyline(QPolygon{{4,2},{4,6},{8,6}}); break;
        case Symbol::Gallery:
            p->drawRoundedRect(QRectF(2,3,16,14),2,2); p->drawLine(8,3,8,17); p->drawLine(2,10,8,10); break;
        case Symbol::Menu:
            for(int y:{5,10,15})p->drawLine(3,y,17,y);
            break;
        case Symbol::Inbox:
            p->drawPolygon(QPolygon{{2,11},{5,4},{15,4},{18,11},{18,17},{2,17}});
            p->drawPolyline(QPolygon{{2,11},{7,11},{8,13},{12,13},{13,11},{18,11}});
            break;
        case Symbol::Spark:
            p->drawPolygon(QPolygonF{{8.5,3},{10.5,9},{16,11},{10.5,13},{8.5,18},{6.5,13},{2,11},{6.5,9}});
            p->drawLine(16,2,16,6); p->drawLine(14,4,18,4); break;
        case Symbol::Single:
            p->drawRoundedRect(QRectF(2,3,16,14),2,2); break;
        case Symbol::Grid:
            for(int x:{2,11})for(int y:{2,11})p->drawRoundedRect(QRectF(x,y,6.5,6.5),1.5,1.5);
            break;
        case Symbol::ZoomIn:
        case Symbol::ZoomOut:
            p->drawLine(3,10,17,10);
            if(symbol==Symbol::ZoomIn)p->drawLine(10,3,10,17);
            break;
        case Symbol::Small:
            for(int x:{5,11})for(int y:{5,11})p->drawRoundedRect(QRectF(x,y,3.5,3.5),.7,.7);
            break;
        case Symbol::Large:
            p->drawRoundedRect(QRectF(3,3,14,14),2,2); break;
        case Symbol::Stack:
            p->drawRoundedRect(QRectF(2,8,16,10),2,2); p->drawLine(4,5,16,5); p->drawLine(6,2,14,2); break;
        }
        p->restore();
    }
    QPixmap scaledPixmap(const QSize& size,QIcon::Mode mode,QIcon::State state,qreal scale) override {
        QPixmap result(size); result.fill(Qt::transparent);
        QPainter p(&result); paint(&p,QRect(QPoint(),size),mode,state); p.end();
        result.setDevicePixelRatio(scale);
        return result;
    }
    QPixmap pixmap(const QSize& size,QIcon::Mode mode,QIcon::State state) override {
        return scaledPixmap(size,mode,state,1.);
    }
};
inline QIcon icon(Symbol s,bool overlay=false) { return QIcon(new Glyph(s,overlay)); }

inline QIcon desktop(const QString& name,const QIcon& fallback={}) {
    const auto source=QIcon::fromTheme(name,fallback);
    return source.isNull()?QIcon():QIcon(new Glyph(source));
}

inline void check(QPainter& p,const QRectF& box,bool marked,bool hot,const QColor& accent,const QColor& ink,
                  const QColor& outline,const QColor& surface) {
    p.setPen(QPen(hot || marked?accent:outline,hot?2:1.3));
    p.setBrush(marked?accent:surface);
    p.drawEllipse(box);
    if(marked) {
        const auto center=box.center();
        p.setPen(QPen(ink,2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolyline(QPolygonF{center-QPointF(4,0),center+QPointF(-1,3),center+QPointF(4,-3)});
    }
}

class Filter final : public QCheckBox {
public:
    explicit Filter(const QString& name,QWidget* parent=nullptr):QCheckBox(name,parent) {
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
        setAttribute(Qt::WA_Hover);
    }
    QSize sizeHint() const override { return {text().isEmpty()?32:fontMetrics().horizontalAdvance(text())+35,qMax(30,fontMetrics().height()+9)}; }
protected:
    bool hitButton(const QPoint& pos) const override { return rect().contains(pos); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        const auto pal=palette();
        const auto accent=pal.color(QPalette::Highlight);
        const bool hot=underMouse() || isDown();
        const auto ink=pal.color(QPalette::WindowText);
        p.setPen(hasFocus()?QPen(accent,1.5):QPen(Qt::NoPen));
        QColor tint=accent; tint.setAlpha(hot?52:33);
        p.setBrush(isChecked()?tint:pal.color(hot?QPalette::Midlight:QPalette::Button));
        p.drawRoundedRect(QRectF(rect()).adjusted(1,1,-1,-1),6,6);
        const auto visual=[&](QRect r){ return QStyle::visualRect(layoutDirection(),rect(),r); };
        const auto glyph=objectName()=="groupProjects"?Symbol::Stack:objectName()=="incomingOnly"?Symbol::Inbox:
                         objectName()=="unviewedOnly"?Symbol::Spark:Symbol::Desktop;
        const auto area=visual({8,(height()-16)/2,16,16});
        if(glyph==Symbol::Desktop)
            check(p,area,isChecked(),hot,accent,pal.color(QPalette::HighlightedText),pal.color(QPalette::PlaceholderText),pal.color(QPalette::Base));
        else Chrome::icon(glyph).paint(&p,area,Qt::AlignCenter,QIcon::Normal,isChecked()?QIcon::On:QIcon::Off);
        p.setPen(isChecked()?accent:ink);
        p.drawText(visual(rect().adjusted(28,0,-6,0)),Qt::AlignVCenter|Qt::AlignLeading,text());
    }
};
}
