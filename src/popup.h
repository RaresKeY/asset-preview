#pragma once
#include "theme.h"
#include <QAbstractItemView>
#include <QComboBox>
#include <QEvent>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QScrollBar>
#include <QWindow>

namespace Popup {
inline constexpr int Inset=7;

inline QString listStyle() {
    return Theme::scrollBar()+QStringLiteral(R"(
        QWidget#qt_scrollarea_vcontainer, QScrollBar:vertical { background:palette(alternate-base); }
        QAbstractItemView { color:palette(text); background:transparent; border:none; outline:none; }
    )");
}

// Keep the shadow inside the transparent native surface. Desktop compositors
// needn't add decorations to a Qt::Popup or support background blur.
inline void paint(QWidget* widget,int radius=14) {
    QPainter p(widget);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(widget->rect(),Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);
    const auto panel=QRectF(widget->rect()).adjusted(Inset+.5,Inset+.5,-Inset-.5,-Inset-.5);
    const auto pal=QApplication::palette();
    p.setPen(Qt::NoPen);
    const int strength=Theme::effective()=="dark"?5:3;
    for(int i=Inset-1;i>=1;--i) {
        p.setBrush(QColor(0,0,0,(Inset-i)*strength));
        p.drawRoundedRect(panel.adjusted(-i,1-i,i,1+i),radius+i,radius+i);
    }
    p.setBrush(pal.alternateBase());
    p.setPen(pal.mid().color());
    p.drawRoundedRect(panel,radius,radius);
}

// Paint beneath Qt's native action and item views. They retain ownership
// of keyboard navigation, grabs, screen-edge flipping and submenu delays.
class Surface final : public QObject {
public:
    explicit Surface(QWidget* widget,QWidget* source=nullptr):QObject(widget),anchor(source) {
        widget->setAttribute(Qt::WA_TranslucentBackground);
        widget->installEventFilter(this);
    }
    bool eventFilter(QObject* target,QEvent* event) override {
        auto* widget=static_cast<QWidget*>(target);
        if(event->type()==QEvent::Paint) {
            paint(widget);
            // Combo contents are child views. Suppress the style's second
            // rectangular frame around the outside of the rounded surface.
            if(anchor)return true;
        }
        if(event->type()==QEvent::Show && anchor) {
            // Anchor a wide chooser to the field's trailing edge near the
            // window boundary. Qt still decides whether to open above or below.
            const auto* owner=anchor->window();
            // Qt Wayland uses the unscaled combo rect for xdg_positioner even
            // when QT_SCALE_FACTOR scales the surface. Leave compositor scaling
            // alone and supply the matching surface coordinates for this case.
            const qreal scale=qEnvironmentVariable("QT_SCALE_FACTOR").toDouble();
            if(scale>0 && scale!=1 && widget->windowHandle() &&
               QApplication::platformName().startsWith("wayland")) {
                const auto pos=anchor->mapTo(owner,QPoint());
                const QRectF rect(pos.x()*scale,pos.y()*scale,anchor->width()*scale,anchor->height()*scale);
                widget->windowHandle()->setProperty("_q_waylandPopupAnchorRect",rect.toRect());
            }
            const int left=owner->mapToGlobal(QPoint()).x();
            const int right=left+owner->width()-widget->width();
            const int start=anchor->mapToGlobal(QPoint()).x();
            const int end=start+anchor->width();
            if(right>=left) {
                const int x=start-Inset<=right?start-Inset:end+Inset-widget->width();
                widget->move(qBound(left,x,right),widget->y());
            }
        }
        return false;
    }
private:
    QPointer<QWidget> anchor;
};

inline void prepareMenu(QMenu* menu) {
    new Surface(menu);
    menu->setStyleSheet(Theme::menu());
}

inline QPoint below(const QWidget* button,int width) {
    const auto* owner=button->window();
    const auto anchor=button->mapTo(owner,QPoint(button->width(),button->height()));
    const auto x=qBound(0,anchor.x()-width+Inset,qMax(0,owner->width()-width));
    return owner->mapToGlobal(QPoint(x,anchor.y()+1));
}

class ComboBox : public QComboBox {
    QPointer<QWidget> styledPopup;
public:
    using QComboBox::QComboBox;
    void showPopup() override {
        auto* list=view();
        auto* popup=list->window();
        if(popup!=window() && popup->windowType()==Qt::Popup && popup!=styledPopup) {
            styledPopup=popup;
            if(auto* frame=qobject_cast<QFrame*>(popup))frame->setFrameShape(QFrame::NoFrame);
            popup->setWindowFlag(Qt::NoDropShadowWindowHint);
            new Surface(popup,this);
            popup->setObjectName("pickerPopup");
            popup->setStyleSheet(listStyle()+R"(
                #pickerPopup { background:transparent; border:none; }
                QAbstractItemView { padding:13px 8px; }
            )");
            list->viewport()->setAutoFillBackground(false);
            list->verticalScrollBar()->setAttribute(Qt::WA_OpaquePaintEvent,false);
        }
        QComboBox::showPopup();
    }
};
}
