#pragma once

#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <algorithm>
#include <array>
#include <functional>

namespace preview {
class PartPreviews final : public QFrame {
public:
    explicit PartPreviews(QWidget* parent) : QFrame(parent) {
        setObjectName("partPreviews");
        setAccessibleName("Selected part UVs and texture maps");
        setStyleSheet("QFrame#partPreviews{background:#232629;border:1px solid #454b50;}"
            "QLabel{color:#d8dde3;background:transparent;}"
            "QToolButton{color:#e8edf3;background:#2c3033;border:1px solid #454b50;padding:2px;}"
            "QToolButton:hover{background:#3a4249;} QToolButton:focus{border-color:#3daee9;}"
            "QToolButton:disabled{color:#78828a;background:#232629;}");
        auto* layout=new QVBoxLayout(this); layout->setContentsMargins(Margin,Margin,Margin,Margin); layout->setSpacing(3);
        auto* actions=new QHBoxLayout; actions->setSpacing(3);
        grip=button("Drag to resize pictures","↖",this);
        grip->setFixedSize(18,24); grip->setCursor(Qt::SizeFDiagCursor); grip->setFocusPolicy(Qt::NoFocus);
        grip->installEventFilter(this); actions->addWidget(grip);
        summary=new QLabel(this); summary->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        actions->addWidget(summary,1);
        remove=button("Remove last picture","−",this);
        add=button("Add another picture","+",this);
        actions->addWidget(remove); actions->addWidget(add);
        layout->addLayout(actions);
        auto* pictures=new QHBoxLayout; pictures->setSpacing(Gap); layout->addLayout(pictures);
        for(int i=0;i<int(tiles.size());++i) {
            auto& tile=tiles[i];
            tile.widget=new QWidget(this); tile.widget->setFixedWidth(pictureSize.width());
            auto* stack=new QVBoxLayout(tile.widget); stack->setContentsMargins(0,0,0,0); stack->setSpacing(2);
            auto* navigation=new QHBoxLayout; navigation->setSpacing(1);
            tile.prev=button("Previous UV or map","‹",tile.widget);
            tile.next=button("Next UV or map","›",tile.widget);
            tile.label=new QLabel(tile.widget); tile.label->setAlignment(Qt::AlignCenter);
            tile.label->setTextFormat(Qt::PlainText); tile.label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            navigation->addWidget(tile.prev); navigation->addWidget(tile.label,1); navigation->addWidget(tile.next);
            stack->addLayout(navigation);
            tile.picture=new Picture(tile.widget); tile.picture->setAlignment(Qt::AlignCenter);
            tile.picture->setFixedSize(pictureSize); tile.picture->setStyleSheet("background:#191c1e;");
            stack->addWidget(tile.picture);
            tile.detail=new QLabel(tile.widget); tile.detail->setAlignment(Qt::AlignCenter);
            tile.detail->setTextFormat(Qt::PlainText); tile.detail->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            stack->addWidget(tile.detail);
            pictures->addWidget(tile.widget);
            connect(tile.prev,&QToolButton::clicked,this,[this,i] { showPage(i,tiles[i].page-1); });
            connect(tile.next,&QToolButton::clicked,this,[this,i] { showPage(i,tiles[i].page+1); });
            tile.widget->hide();
        }
        connect(add,&QToolButton::clicked,this,[this] {
            if(count>=maximum()) return;
            const int index=count++;
            showPage(index,index?tiles[index-1].page+1:0); sync();
        });
        connect(remove,&QToolButton::clicked,this,[this] {
            if(count==0) return;
            tiles[--count].picture->setRaster({}); tiles[count].page=-1; sync();
        });
    }

    void setContent(const QString& key,const QString& headline,const QJsonArray& pages,std::function<QImage(int)> fetch) {
        if(key==selection && pages==descriptions) return;
        selection=key; descriptions=pages; image=std::move(fetch);
        summary->setToolTip(headline);
        for(auto* control:{add,remove}) control->setVisible(!pages.isEmpty());
        for(auto& tile:tiles) { tile.page=-1; tile.picture->setRaster({}); }
        count=pages.isEmpty()?0:1;
        if(count) showPage(0,0);
        sync();
    }
    void placeAt(int right,int bottom,int availableWidth,int availableHeight) {
        anchor={right,bottom}; room={availableWidth,availableHeight};
        sync();
    }
    QJsonObject describe(QWidget* root) const {
        auto bounds=[&](QWidget* widget) {
            const auto p=widget->mapTo(root,QPoint());
            return QJsonObject{{"x",p.x()},{"y",p.y()},{"width",widget->width()},{"height",widget->height()},{"visible",widget->isVisible()}};
        };
        auto result=bounds(const_cast<PartPreviews*>(this));
        result["add"]=bounds(add); result["remove"]=bounds(remove); result["resize"]=bounds(grip);
        QJsonArray pages;
        for(const auto& tile:tiles) if(tile.widget->isVisible())
            pages.append(QJsonObject{{"index",tile.page},{"label",tile.label->toolTip()},
                {"image",tile.picture->hasImage()},{"previous",bounds(tile.prev)},{"next",bounds(tile.next)}});
        result["pictures"]=pages;
        return result;
    }
private:
    static constexpr int Margin=4,Gap=4;
    static constexpr QSize MinPicture{120,72},MaxPicture{512,512};

    class Picture final : public QLabel {
    public:
        using QLabel::QLabel;
        void setRaster(QImage image) {
            raster=std::move(image);
            setText(raster.isNull()?"Preview unavailable":QString()); update();
        }
        bool hasImage() const { return !raster.isNull(); }
    protected:
        void paintEvent(QPaintEvent* event) override {
            QLabel::paintEvent(event);
            if(raster.isNull()) return;
            const auto scaled=raster.size().scaled(size(),Qt::KeepAspectRatio);
            const QPoint origin((width()-scaled.width())/2,(height()-scaled.height())/2);
            QPainter painter(this);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(QRect(origin,scaled),raster);
        }
    private:
        QImage raster;
    };
    struct Tile { QWidget* widget; QLabel *label,*detail; Picture* picture; QToolButton *prev,*next; int page=-1; };

    static QToolButton* button(const QString& name,const QString& text,QWidget* parent) {
        auto* control=new QToolButton(parent); control->setText(text);
        control->setToolTip(name); control->setAccessibleName(name); control->setMinimumSize(26,24);
        return control;
    }
    int maximum() const { return std::min(int(descriptions.size()),available); }
    void sync() {
        const int innerWidth=room.width()-2*Margin;
        available=std::clamp((innerWidth+Gap)/(MinPicture.width()+Gap),0,int(tiles.size()));
        const int shown=std::min(count,available);
        grip->setVisible(shown>0);
        for(int i=0;i<int(tiles.size());++i) tiles[i].widget->setVisible(i<shown);
        add->setEnabled(count<maximum()); remove->setEnabled(count>0);
        const int chrome=layout()->sizeHint().height()-(shown?pictureSize.height():0);
        const QString headline=summary->toolTip();
        if(headline.isEmpty() || room.width()<MinPicture.width()+2*Margin ||
                room.height()<chrome+(count?MinPicture.height():0)) {
            hide(); return;
        }

        const int maxWidth=shown?(innerWidth-(shown-1)*Gap)/shown:innerWidth;
        const QSize fitted(std::min(wantedSize.width(),maxWidth),std::min(wantedSize.height(),room.height()-chrome));
        if(shown && fitted!=pictureSize) {
            pictureSize=fitted;
            for(auto& tile:tiles) {
                tile.widget->setFixedWidth(fitted.width()); tile.picture->setFixedSize(fitted);
                fitText(tile);
            }
        }
        const auto controlWidth=[](QToolButton* button) { return std::max(button->minimumWidth(),button->sizeHint().width()); };
        const int actionsWidth=descriptions.isEmpty()?0:controlWidth(add)+controlWidth(remove)+6;
        const int controlsWidth=actionsWidth+(shown?grip->width()+3:0);
        const int panelWidth=shown?2*Margin+shown*pictureSize.width()+(shown-1)*Gap:
            std::min(room.width(),2*Margin+controlsWidth+summary->fontMetrics().horizontalAdvance(headline));
        const auto text=summary->fontMetrics().elidedText(headline,Qt::ElideRight,std::max(0,panelWidth-2*Margin-controlsWidth));
        if(summary->text()!=text) summary->setText(text);
        const QSize size(panelWidth,layout()->sizeHint().height());
        setGeometry(QRect(anchor-QPoint(size.width(),size.height()),size));
        show();
    }
    void fitText(Tile& tile) {
        tile.label->setText(tile.label->fontMetrics().elidedText(tile.label->toolTip(),Qt::ElideRight,pictureSize.width()-54));
        if(tile.page<0) return;
        const auto detail=descriptions[tile.page].toObject()["detail"].toString();
        tile.detail->setText(tile.detail->fontMetrics().elidedText(detail,Qt::ElideRight,pictureSize.width()));
    }
    bool eventFilter(QObject* watched,QEvent* event) override {
        if(watched!=grip) return QFrame::eventFilter(watched,event);
        switch(event->type()) {
        case QEvent::MouseButtonPress: {
            auto* mouse=static_cast<QMouseEvent*>(event);
            if(mouse->button()!=Qt::LeftButton) break;
            dragOrigin=mouse->globalPosition().toPoint(); dragSize=pictureSize;
            dragColumns=std::min(count,available);
            return true;
        }
        case QEvent::MouseMove: {
            auto* mouse=static_cast<QMouseEvent*>(event);
            if(!dragColumns || !mouse->buttons().testFlag(Qt::LeftButton)) break;
            // The grip moves with the frame. Only global coordinates stay fixed.
            const auto delta=dragOrigin-mouse->globalPosition().toPoint();
            wantedSize=(dragSize+QSize(delta.x()/dragColumns,delta.y())).expandedTo(MinPicture).boundedTo(MaxPicture);
            sync();
            return true;
        }
        case QEvent::MouseButtonRelease:
        case QEvent::UngrabMouse:
            dragColumns=0; break;
        default: break;
        }
        return QFrame::eventFilter(watched,event);
    }
    void showPage(int index,int page) {
        if(descriptions.isEmpty()) return;
        auto& tile=tiles[index];
        const int size=int(descriptions.size());
        page=(page+size)%size;
        if(page==tile.page) return;
        tile.page=page;
        const auto description=descriptions[page].toObject();
        const auto label=description["label"].toString();
        const auto detail=description["detail"].toString();
        tile.label->setToolTip(label);
        tile.detail->setToolTip(QStringList{detail,description["primitive"].toString(),description["material"].toString(),description["image"].toString()}.join("\n").trimmed());
        fitText(tile);
        tile.picture->setRaster(image?image(page):QImage{});
        tile.prev->setEnabled(size>1); tile.next->setEnabled(size>1);
    }
    std::array<Tile,3> tiles{};
    QLabel* summary;
    QToolButton *add,*remove,*grip;
    QJsonArray descriptions;
    QString selection;
    std::function<QImage(int)> image;
    QSize pictureSize{182,96},wantedSize=pictureSize,room{0,0},dragSize;
    QPoint anchor,dragOrigin;
    int count=0,available=0,dragColumns=0;
};
}
