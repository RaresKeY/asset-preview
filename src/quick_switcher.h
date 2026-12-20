#pragma once
#include "library_rail.h"
#include <QButtonGroup>
#include <QDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainterPath>
#include <QScrollBar>
#include <algorithm>
#include <array>

namespace Library {
class Switcher final : public QDialog {
public:
    struct Target {
        QString id,label,detail,keywords;
        bool project;
    };
    std::function<void(QString,bool)> chosen;
    std::function<QImage(const QString&)> thumbnail;
    explicit Switcher(QWidget* owner):QDialog(owner,Qt::Popup|Qt::FramelessWindowHint) {
        setObjectName("quickSwitcher");
        setAccessibleName("Jump to a project or preview");
        setAttribute(Qt::WA_DeleteOnClose);
        setAttribute(Qt::WA_TranslucentBackground);
        setStyleSheet(Theme::scrollBar()+R"(
            QLineEdit { color:palette(text); background:transparent; border:none; padding:0 4px; }
            QListWidget { background:transparent; border:none; outline:none; }
            QLabel { color:palette(placeholder-text); }
            QToolButton { color:palette(text); border-radius:8px; background:transparent; padding:5px 11px; }
            QToolButton:hover { background:palette(midlight); }
            QToolButton:checked { color:palette(highlighted-text); background:palette(highlight); }
        )");
        auto* column=new QVBoxLayout(this); column->setContentsMargins(13,12,13,12); column->setSpacing(6);
        auto* search=new QHBoxLayout;
        auto* glass=new QLabel(this); glass->setPixmap(Chrome::icon(Chrome::Symbol::Search).pixmap(22,22));
        search->addSpacing(9); search->addWidget(glass);
        query=new QLineEdit(this); query->setAccessibleName("Find projects and previews");
        query->setPlaceholderText("Find a project or preview"); clearAction(query);
        query->setFont(type(font(),18,QFont::Medium)); query->setFixedHeight(39);
        query->installEventFilter(this);
        search->addWidget(query,1);
        auto* escape=new QToolButton;
        escape->setText("Esc"); escape->setAccessibleName("Cancel"); escape->setCursor(Qt::PointingHandCursor);
        escape->setFocusPolicy(Qt::NoFocus);
        connect(escape,&QToolButton::clicked,this,&QDialog::reject);
        search->addWidget(escape); column->addLayout(search);
        auto* scopes=new QHBoxLayout;
        auto* group=new QButtonGroup(this);
        for(const auto& name:QStringList{"All","Projects","Previews"}) {
            auto* button=new QToolButton;
            button->setText(name); button->setCheckable(true); button->setFocusPolicy(Qt::NoFocus);
            button->setCursor(Qt::PointingHandCursor); button->setToolTip("Switch filter (Tab)");
            group->addButton(button,group->buttons().size());
            scopes->addWidget(button);
        }
        tabs=group;
        group->button(0)->setChecked(true);
        scopes->addStretch();
        matches=new QLabel; matches->setContentsMargins(0,0,10,0); scopes->addWidget(matches);
        column->addLayout(scopes);
        results=new QListWidget; results->setUniformItemSizes(true); results->setFrameShape(QFrame::NoFrame);
        results->setMouseTracking(true); results->viewport()->setCursor(Qt::PointingHandCursor);
        results->setFocusPolicy(Qt::NoFocus); results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        results->setAccessibleName("Search results");
        results->setItemDelegate(new Row(this)); column->addWidget(results,1);
        empty=new QLabel("No matches. Try a shorter name.");
        empty->setAlignment(Qt::AlignCenter); column->addWidget(empty,1);
        auto* hints=new QLabel("↑ ↓   Navigate        ↵   Open        Tab   Change filter");
        hints->setContentsMargins(10,3,0,1); column->addWidget(hints);
        connect(query,&QLineEdit::textChanged,this,[this]{refine();});
        connect(group,&QButtonGroup::idClicked,this,[this]{refine();});
        connect(results,&QListWidget::itemClicked,this,[this](QListWidgetItem*){openCurrent();});
    }
    void present(QList<Target> entries) {
        targets=std::move(entries);
        for(auto& entry:targets)
            entry.keywords=(entry.label+" "+entry.detail+" "+entry.keywords+" "+entry.id).toCaseFolded();
        const auto* owner=parentWidget();
        resize(qMin(620,owner->width()-36),qMin(518,owner->height()-56));
        move(owner->mapToGlobal(QPoint((owner->width()-width())/2,(owner->height()-height())/3)));
        refine(); show(); query->setFocus(Qt::ShortcutFocusReason);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(palette().alternateBase()); p.setPen(palette().mid().color());
        p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),18,18);
    }
    bool eventFilter(QObject* object,QEvent* event) override {
        if(object==query && event->type()==QEvent::KeyPress) {
            auto* key=static_cast<QKeyEvent*>(event);
            switch(key->key()) {
            case Qt::Key_Down: case Qt::Key_Up:
                if(results->count())results->setCurrentRow(std::clamp(results->currentRow()+(key->key()==Qt::Key_Down?1:-1),0,results->count()-1));
                return true;
            case Qt::Key_Return: case Qt::Key_Enter:openCurrent();return true;
            case Qt::Key_Tab: case Qt::Key_Backtab:
                tabs->button((tabs->checkedId()+(key->modifiers() & Qt::ShiftModifier?2:1))%3)->click();
                return true;
            case Qt::Key_Escape:reject();return true;
            }
        }
        return QDialog::eventFilter(object,event);
    }
private:
    QLineEdit* query;
    QButtonGroup* tabs;
    QListWidget* results;
    QLabel *matches,*empty;
    QList<Target> targets;
    void openCurrent() {
        if(!results->currentItem())return;
        const auto& item=targets.at(results->currentItem()->data(Qt::UserRole).toInt());
        const auto id=item.id;
        const bool project=item.project;
        const auto route=chosen;
        accept();
        if(route)route(id,project);
    }
    void refine() {
        const auto phrase=query->text().simplified().toCaseFolded();
        const auto terms=phrase.split(' ',Qt::SkipEmptyParts);
        const int scope=tabs->checkedId();
        // Bound widget construction even when a short prefix matches the whole registry.
        std::array<QList<int>,4> ranked;
        int total=0,recents=0;
        for(int i=0;i<targets.size();++i) {
            const auto& item=targets.at(i);
            if((scope==1 && !item.project) || (scope==2 && item.project))continue;
            if(!std::all_of(terms.cbegin(),terms.cend(),[&](const auto& word){return item.keywords.contains(word);}))continue;
            ++total;
            const int rank=phrase.isEmpty()?(item.project?1:recents++<5?0:2):
                !item.label.compare(phrase,Qt::CaseInsensitive)?0:
                item.keywords.startsWith(phrase)?1:item.label.contains(phrase,Qt::CaseInsensitive)?2:3;
            if(ranked[rank].size()<80)ranked[rank].append(i);
        }
        results->clear();
        for(const auto& group:ranked)for(const auto index:group) {
            if(results->count()>=80)break;
            const auto& target=targets.at(index);
            auto* row=new QListWidgetItem(target.label,results);
            row->setData(Qt::UserRole,index);
            row->setToolTip(target.label+"\n"+target.detail);
            row->setData(Qt::AccessibleDescriptionRole,target.detail);
        }
        matches->setText(total>80?QString("80 of %1").arg(total):QString::number(total));
        empty->setVisible(!total); results->setVisible(total>0);
        if(total) { results->setCurrentRow(0); results->scrollToTop(); }
    }
    class Row final : public QStyledItemDelegate {
        Switcher* owner;
    public:
        explicit Row(Switcher* parent):QStyledItemDelegate(parent),owner(parent) {}
        QSize sizeHint(const QStyleOptionViewItem&,const QModelIndex&) const override {return {200,56};}
        void paint(QPainter* p,const QStyleOptionViewItem& o,const QModelIndex& index) const override {
            const auto& item=owner->targets.at(index.data(Qt::UserRole).toInt());
            p->save(); p->setRenderHint(QPainter::Antialiasing);
            const auto pal=QApplication::palette();
            const auto selected=o.state & QStyle::State_Selected;
            if(selected || (o.state & QStyle::State_MouseOver)) {
                p->setPen(Qt::NoPen);
                auto accent=pal.highlight().color(); accent.setAlpha(38);
                p->setBrush(selected?accent:pal.midlight().color());
                p->drawRoundedRect(o.rect.adjusted(0,1,0,-1),10,10);
            }
            const auto mark=QRect(o.rect.x()+12,o.rect.y()+10,44,36);
            const auto image=(!item.project && owner->thumbnail)?owner->thumbnail(item.id):QImage();
            if(image.isNull()) {
                const auto glyph=item.project?projectIcon(item.id):Chrome::icon(Chrome::Symbol::File);
                glyph.paint(p,mark.adjusted(10,6,-10,-6));
            } else {
                p->setRenderHint(QPainter::SmoothPixmapTransform);
                const auto size=image.size().scaled(mark.size(),Qt::KeepAspectRatio);
                p->drawImage(QRect(mark.center()-QPoint(size.width()/2,size.height()/2),size),image);
            }
            const auto text=o.rect.adjusted(66,6,-36,-6);
            p->setFont(type(owner->font(),14,QFont::DemiBold)); p->setPen(pal.text().color());
            p->drawText(text.adjusted(0,0,0,-21),Qt::AlignVCenter,p->fontMetrics().elidedText(item.label,Qt::ElideMiddle,text.width()));
            p->setFont(type(owner->font(),12)); p->setPen(pal.placeholderText().color());
            p->drawText(text.adjusted(0,20,0,0),Qt::AlignVCenter,p->fontMetrics().elidedText(item.detail,Qt::ElideMiddle,text.width()));
            if(selected)Chrome::icon(Chrome::Symbol::Forward).paint(p,o.rect.right()-28,o.rect.center().y()-8,16,16);
            p->restore();
        }
    };
};
}
