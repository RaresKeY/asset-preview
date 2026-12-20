#pragma once
#include "library_rail.h"

namespace Library {
// Look up resident thumbnails at paint time, without retaining a second
// image cache, warming hidden previews or decoding files for a popup.
class PreviewRow final : public QStyledItemDelegate {
public:
    static constexpr int Height=46;
    static constexpr int ThumbnailId=Qt::UserRole+1;
    std::function<QImage(const QString&)> thumbnail;

    explicit PreviewRow(QObject* owner):QStyledItemDelegate(owner) {}
    QSize sizeHint(const QStyleOptionViewItem&,const QModelIndex&) const override {return {200,Height};}
    void paint(QPainter* p,const QStyleOptionViewItem& o,const QModelIndex& index) const override {
        const auto pal=QApplication::palette();
        const bool selected=o.state & QStyle::State_Selected;
        const bool hover=o.state & QStyle::State_MouseOver;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        if(selected || hover) {
            auto accent=pal.highlight().color(); accent.setAlpha(38);
            p->setBrush(selected?accent:pal.midlight().color());
            p->drawRoundedRect(o.rect.adjusted(0,1,0,-1),6,6);
        }
        const auto visual=[&](QRect r){return QStyle::visualRect(o.direction,o.rect,r);};
        const int y=o.rect.center().y();
        const auto mark=visual({o.rect.x()+7,y-16,44,32});
        const auto id=index.data(ThumbnailId).toString();
        const auto image=(!id.isEmpty() && thumbnail)?thumbnail(id):QImage();
        if(image.isNull()) {
            const auto icon=qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
            icon.paint(p,mark.adjusted(11,5,-11,-5));
        } else {
            p->save();
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            QPainterPath clip;
            clip.addRoundedRect(mark,5,5);
            p->setClipPath(clip,Qt::IntersectClip);
            const auto size=image.size().scaled(mark.size(),Qt::KeepAspectRatioByExpanding);
            QRect destination(QPoint(),size);
            destination.moveCenter(mark.center());
            p->drawImage(destination,image);
            p->restore();
        }
        const auto text=visual(o.rect.adjusted(60,3,-26,-3));
        p->setFont(type(o.font,14,QFont::DemiBold)); p->setPen(pal.text().color());
        p->drawText(text.adjusted(0,0,0,-18),Qt::AlignVCenter|Qt::AlignLeading,
                    p->fontMetrics().elidedText(index.data().toString(),Qt::ElideMiddle,text.width()));
        p->setFont(type(o.font,12)); p->setPen(pal.placeholderText().color());
        p->drawText(text.adjusted(0,18,0,0),Qt::AlignVCenter|Qt::AlignLeading,
                    p->fontMetrics().elidedText(index.data(Qt::AccessibleDescriptionRole).toString(),Qt::ElideMiddle,text.width()));
        if(selected || hover)Chrome::icon(o.direction==Qt::RightToLeft?Chrome::Symbol::Back:Chrome::Symbol::Forward)
            .paint(p,visual({o.rect.right()-21,y-8,16,16}));
        p->restore();
    }
};
}
