#pragma once
#include <QComboBox>
#include <QListView>
#include <QStyledItemDelegate>
#include <QStylePainter>
#include <QStyleOptionComboBox>

class PreviewComboBox final : public QComboBox {
    class Rows final : public QStyledItemDelegate {
        QComboBox* owner;

        static void layoutGlyph(QPainter& painter,QRect box,int row) {
            painter.save();
            painter.translate(box.topLeft());
            painter.setBrush(Qt::NoBrush);
            if(row>=1 && row<=3) {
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
    public:
        explicit Rows(QComboBox* combo) : QStyledItemDelegate(combo),owner(combo) {}
        QSize sizeHint(const QStyleOptionViewItem& option,const QModelIndex&) const override {
            // Fixed row metrics keep opening a large registry independent of label count.
            return {owner->width(),qMax(27,option.fontMetrics.height()+9)};
        }
        void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index) const override {
            auto row=option;
            initStyleOption(&row,index);
            const bool checked=index.row()==owner->currentIndex();
            const auto ink=row.palette.color(QPalette::Text);
            const auto accent=row.palette.color(QPalette::Highlight);
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            const auto area=row.rect.adjusted(3,1,-3,-1);
            if(row.state & (QStyle::State_Selected|QStyle::State_MouseOver)) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(row.palette.color(QPalette::Midlight));
                painter->drawRoundedRect(area,4,4);
            }
            const auto visual=[&](QRect rect) { return QStyle::visualRect(row.direction,area,rect); };
            auto label=area.adjusted(8,0,-26,0);
            const int y=area.center().y();
            if(owner->objectName()=="layoutPicker") {
                painter->setPen(QPen(ink,1.15,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                layoutGlyph(*painter,visual({label.x(),y-8,16,16}),index.row());
                label.adjust(24,0,0,0);
            } else if(!row.icon.isNull()) {
                row.icon.paint(painter,visual({label.x(),y-8,16,16}));
                label.adjust(22,0,0,0);
            }
            painter->setFont(row.font);
            painter->setPen(ink);
            painter->drawText(visual(label),Qt::AlignVCenter|Qt::AlignLeading,
                              row.fontMetrics.elidedText(row.text,Qt::ElideMiddle,label.width()));
            if(checked) {
                const auto center=visual({area.right()-19,y-6,12,12}).center();
                painter->setPen(QPen(accent,1.7,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                painter->drawPolyline(QPolygon{center+QPoint(-4,0),center+QPoint(-1,3),center+QPoint(5,-3)});
            }
            painter->restore();
        }
    };
public:
    explicit PreviewComboBox(QWidget* parent=nullptr) : QComboBox(parent) {
        auto* list=new QListView;
        list->setUniformItemSizes(true);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setMouseTracking(true);
        list->setMinimumWidth(184);
        setView(list);
        setItemDelegate(new Rows(this));
        setMaxVisibleItems(14);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QStyleOptionComboBox option;
        initStyleOption(&option);
        QStylePainter p(this);
        p.drawComplexControl(QStyle::CC_ComboBox,option);
        const int space=width()-30-(option.currentIcon.isNull()?0:option.iconSize.width()+4);
        option.currentText=fontMetrics().elidedText(option.currentText,Qt::ElideMiddle,qMax(0,space));
        p.drawControl(QStyle::CE_ComboBoxLabel,option);
        p.setRenderHint(QPainter::Antialiasing);
        const bool open=view()->isVisible();
        const auto color=palette().color(open?QPalette::Highlight:QPalette::ButtonText);
        p.setPen(QPen(color,1.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        const int y=open?-2:2;
        const QPoint middle(isRightToLeft()?12:width()-12,height()/2+y);
        p.drawPolyline(QPolygon{middle-QPoint(4,2*y),middle,middle+QPoint(4,-2*y)});
    }
};
