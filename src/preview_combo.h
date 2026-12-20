#pragma once
#include "popup.h"
#include <QListView>
#include <QStyledItemDelegate>
#include <QStylePainter>
#include <QStyleOptionComboBox>

class PreviewComboBox final : public Popup::ComboBox {
    class Rows final : public QStyledItemDelegate {
        QComboBox* owner;

    public:
        static void layoutGlyph(QPainter& painter,QRect box,int row) {
            painter.save();
            painter.translate(box.topLeft());
            painter.setBrush(Qt::NoBrush);
            if(row<0) {
                for(int x:{1,9})for(int y:{1,9})painter.drawRoundedRect(QRectF(x,y,6,6),1.4,1.4);
            } else if(row>=1 && row<=3) {
                const int cells=row+1;
                const qreal size=16.0/cells;
                for(int y=0;y<cells;++y)for(int x=0;x<cells;++x)
                    painter.drawRect(QRectF(x*size+1,y*size+1,size-2,size-2));
            } else if(row==4) {
                painter.drawRoundedRect(QRectF(1,5,14,10),2,2);
                painter.drawLine(3,3,13,3);
                painter.drawLine(5,1,11,1);
            } else if(row==5) {
                painter.drawPolygon(QPolygon{{1,3},{6,3},{8,5},{15,5},{15,14},{1,14}});
            } else {
                painter.drawRoundedRect(QRectF(1,2,14,12),2,2);
                if(row==6) {
                    painter.drawLine(6,2,6,14);
                    painter.drawLine(1,8,6,8);
                }
            }
            painter.restore();
        }
        explicit Rows(QComboBox* combo) : QStyledItemDelegate(combo),owner(combo) {}
        QSize sizeHint(const QStyleOptionViewItem& option,const QModelIndex&) const override {
            // Fixed row metrics keep opening a large registry independent of label count.
            return {owner->width(),qMax(32,option.fontMetrics.height()+12)};
        }
        void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index) const override {
            auto row=option;
            initStyleOption(&row,index);
            const bool checked=index.row()==owner->currentIndex();
            const bool enabled=row.state & QStyle::State_Enabled;
            const auto ink=row.palette.color(enabled?QPalette::Active:QPalette::Disabled,QPalette::Text);
            const auto accent=row.palette.color(QPalette::Highlight);
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            const auto area=row.rect.adjusted(3,1,-3,-1);
            if(enabled && (row.state & (QStyle::State_Selected|QStyle::State_MouseOver))) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(row.palette.color(QPalette::Midlight));
                painter->drawRoundedRect(area,6,6);
            }
            const auto visual=[&](QRect rect) { return QStyle::visualRect(row.direction,area,rect); };
            auto label=area.adjusted(8,0,-25,0);
            const int y=area.center().y();
            if(owner->objectName()=="layoutPicker" || owner->objectName()=="projectDensity") {
                painter->setPen(QPen(ink,1.15,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                layoutGlyph(*painter,visual({label.x(),y-8,16,16}),owner->objectName()=="projectDensity" && !index.row()?-1:index.row());
                label.adjust(22,0,0,0);
            } else if(!row.icon.isNull()) {
                row.icon.paint(painter,visual({label.x(),y-8,16,16}));
                label.adjust(22,0,0,0);
            }
            if(checked)row.font.setWeight(QFont::DemiBold);
            painter->setFont(row.font);
            painter->setPen(ink);
            painter->drawText(visual(label),Qt::AlignVCenter|Qt::AlignLeading,
                              painter->fontMetrics().elidedText(row.text,Qt::ElideMiddle,label.width()));
            if(checked) {
                const auto center=visual({area.right()-19,y-6,12,12}).center();
                painter->setPen(QPen(accent,1.7,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                painter->drawPolyline(QPolygon{center+QPoint(-4,0),center+QPoint(-1,3),center+QPoint(5,-3)});
            }
            painter->restore();
        }
    };
public:
    explicit PreviewComboBox(QWidget* parent=nullptr) : Popup::ComboBox(parent) {
        auto* list=new QListView;
        list->setUniformItemSizes(true);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        list->viewport()->setCursor(Qt::PointingHandCursor);
        setView(list);
        setItemDelegate(new Rows(this));
        setMaxVisibleItems(14);
    }
    void showPopup() override {
        const auto* owner=window();
        const auto origin=mapTo(owner,QPoint());
        const int room=qMax(origin.y(),owner->height()-origin.y()-height());
        setMaxVisibleItems(qBound(3,(room-22)/qMax(32,fontMetrics().height()+12),14));
        const bool named=objectName()=="projectFilter" || objectName()=="projectMember" || objectName()=="previewSelection";
        // Wayland can anchor a native combo to the field's leading edge
        // independently of the requested popup position.
        const int space=isRightToLeft()?origin.x()+width():owner->width()-origin.x();
        const int preferred=objectName()=="projectDensity"?136:named?280:184;
        const int minimum=objectName()=="layoutPicker"?160:136;
        view()->setMinimumWidth(qBound(minimum,space,preferred));
        Popup::ComboBox::showPopup();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QStyleOptionComboBox option;
        initStyleOption(&option);
        QStylePainter p(this);
        p.drawComplexControl(QStyle::CC_ComboBox,option);
        p.setRenderHint(QPainter::Antialiasing);
        const auto visual=[&](QRect r){ return QStyle::visualRect(layoutDirection(),rect(),r); };
        auto label=rect().adjusted(8,0,-23,0);
        const auto glyph=visual({label.left(),height()/2-8,16,16});
        const auto ink=palette().color(QPalette::ButtonText);
        const bool arrowOnly=objectName()=="layoutPicker" && width()==42 && (currentIndex()<1 || currentIndex()>3);
        if(objectName()=="layoutPicker" && width()<64) {
            if(!arrowOnly) {
                p.setPen(QPen(palette().color(QPalette::Link),1.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                Rows::layoutGlyph(p,visual({6,height()/2-8,16,16}),currentIndex());
            }
        } else if(objectName()=="layoutPicker" || objectName()=="projectDensity") {
            p.setPen(QPen(ink,1.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            Rows::layoutGlyph(p,glyph,objectName()=="projectDensity" && !currentIndex()?-1:currentIndex());
            label.adjust(23,0,0,0);
        } else if(!option.currentIcon.isNull() && width()>=112) {
            option.currentIcon.paint(&p,glyph);
            label.adjust(22,0,0,0);
        }
        if(objectName()=="layoutPicker" && width()<64)option.currentText.clear();
        const bool placeholder=currentIndex()<0 && !placeholderText().isEmpty();
        if(placeholder)option.currentText=placeholderText();
        p.setPen(placeholder?palette().color(QPalette::PlaceholderText):ink);
        p.drawText(visual(label),Qt::AlignVCenter|Qt::AlignLeading,
                   fontMetrics().elidedText(option.currentText,Qt::ElideMiddle,qMax(0,label.width())));
        const bool open=view()->isVisible();
        const auto color=palette().color(open?QPalette::Highlight:QPalette::ButtonText);
        p.setPen(QPen(color,1.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        const int y=open?-1:1;
        const QPoint middle(arrowOnly?width()/2:isRightToLeft()?12:width()-12,height()/2+y);
        p.drawPolyline(QPolygon{middle-QPoint(4,2*y),middle,middle+QPoint(4,-2*y)});
    }
};
