#pragma once
#include "chrome.h"
#include "project_identity.h"
#include "theme.h"
#include <QJsonObject>
#include <QSlider>
#include <QShortcut>
#include <QLineEdit>
#include <QKeyEvent>
#include <QAction>
#include <QMouseEvent>
#include <QLabel>
#include <QListWidget>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>
#include <functional>

namespace Library {
inline QFont type(QFont font,int pixels,QFont::Weight weight=QFont::Normal) {
    font.setPixelSize(pixels);
    font.setWeight(weight);
    return font;
}

inline void clearAction(QLineEdit* field) {
    auto* clear=field->addAction(Chrome::icon(Chrome::Symbol::Close),QLineEdit::TrailingPosition);
    clear->setText("Clear search");
    clear->setVisible(!field->text().isEmpty());
    QObject::connect(clear,&QAction::triggered,field,&QLineEdit::clear);
    QObject::connect(field,&QLineEdit::textChanged,clear,[clear](const QString& text){clear->setVisible(!text.isEmpty());});
}

inline void drawRow(QPainter& p,const QRect& rect,const QIcon& icon,const QString& title,
                    const QString& count,bool current,bool hover,bool focus,int indent=0) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const auto pal=QApplication::palette();
    const auto accent=pal.color(QPalette::Highlight);
    QColor tint=accent; tint.setAlpha(35);
    p.setPen(focus?QPen(accent,1.4):QPen(Qt::NoPen));
    p.setBrush(current?tint:hover?pal.color(QPalette::Midlight):QColor(Qt::transparent));
    p.drawRoundedRect(QRectF(rect).adjusted(1,1,-1,-1),9,9);
    icon.paint(&p,rect.left()+12+indent,rect.center().y()-9,19,19,Qt::AlignCenter,QIcon::Normal,current?QIcon::On:QIcon::Off);
    const auto font=p.font();
    p.setPen(current?accent:pal.color(QPalette::PlaceholderText));
    p.setFont(type(font,12,QFont::Medium));
    const auto counter=rect.adjusted(0,0,-12,0);
    p.drawText(counter,Qt::AlignVCenter|Qt::AlignRight,count);
    const int margin=p.fontMetrics().horizontalAdvance(count)+21;
    p.setFont(type(font,14,current?QFont::DemiBold:QFont::Medium));
    p.setPen(current?accent:pal.color(QPalette::Text));
    const auto text=rect.adjusted(41+indent,0,-margin,0);
    p.drawText(text,Qt::AlignVCenter|Qt::AlignLeft,p.fontMetrics().elidedText(title,Qt::ElideRight,text.width()));
    p.restore();
}

class SizeSlider final : public QSlider {
public:
    SizeSlider():QSlider(Qt::Horizontal) {
        setFocusPolicy(Qt::StrongFocus);
        setMinimumHeight(30);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto pal=palette();
        const qreal x=9+QStyle::sliderPositionFromValue(minimum(),maximum(),value(),width()-18,isRightToLeft());
        const qreal y=height()*.5;
        p.setPen(QPen(pal.mid().color(),3,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(8,y),QPointF(width()-8,y));
        p.setPen(QPen(pal.highlight().color(),3,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(isRightToLeft()?width()-8:8,y),QPointF(x,y));
        p.setPen(hasFocus()?QPen(pal.highlight().color(),2):QPen(Qt::NoPen));
        p.setBrush(pal.text());
        const qreal radius=underMouse() || isSliderDown()?7:6;
        p.drawEllipse(QPointF(x,y),radius,radius);
    }
    bool event(QEvent* event) override {
        if(event->type()==QEvent::ShortcutOverride) {
            auto* key=static_cast<QKeyEvent*>(event);
            if(key->modifiers()==Qt::NoModifier && (key->key()==Qt::Key_Left || key->key()==Qt::Key_Right)) {
                event->accept();
                return true;
            }
        }
        return QSlider::event(event);
    }
    void mousePressEvent(QMouseEvent* event) override {
        if(event->button()!=Qt::LeftButton)return;
        setFocus(Qt::MouseFocusReason);
        setSliderDown(true); mouseMoveEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if(isSliderDown())setSliderPosition(QStyle::sliderValueFromPosition(minimum(),maximum(),
            qRound(event->position().x())-9,width()-18,isRightToLeft()));
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if(event->button()==Qt::LeftButton)setSliderDown(false);
    }
    void enterEvent(QEnterEvent* e) override { QSlider::enterEvent(e);update(); }
    void leaveEvent(QEvent* e) override { QSlider::leaveEvent(e);update(); }
};

class Shortcut final : public QToolButton {
    QString count;
public:
    Shortcut(QString label,Chrome::Symbol symbol,QWidget* parent):QToolButton(parent) {
        setIcon(Chrome::icon(symbol)); setText(label); setAccessibleName(label);
        setFixedHeight(39); setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setFocusPolicy(Qt::StrongFocus); setAttribute(Qt::WA_Hover); setCursor(Qt::PointingHandCursor);
        setCheckable(true);
    }
    void showCount(int value) {
        const auto next=QString::number(value);
        if(count==next)return;
        count=next; setAccessibleDescription(count+" previews"); update();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        drawRow(p,rect(),icon(),text(),count,isChecked(),underMouse()||isDown(),hasFocus());
    }
};

class ProjectRow final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&,const QModelIndex&) const override { return {120,36}; }
    void paint(QPainter* p,const QStyleOptionViewItem& option,const QModelIndex& index) const override {
        const auto state=option.state;
        drawRow(*p,option.rect,index.data(Qt::DecorationRole).value<QIcon>(),index.data().toString(),
                index.data(Qt::UserRole+1).toString(),state & QStyle::State_Selected,
                state & QStyle::State_MouseOver,state & QStyle::State_HasFocus,index.data(Qt::UserRole+2).toBool()?15:0);
    }
};

class Rail final : public QFrame {
public:
    Shortcut *all,*unseen,*inbox;
    QListWidget* projects;
    QToolButton *folders,*jump;
    std::function<void(const QString&)> choose;
    std::function<void(const QString&,const QPoint&)> organize;
    explicit Rail(QWidget* parent):QFrame(parent) {
        setObjectName("libraryRail"); setFixedWidth(222);
        auto* box=new QVBoxLayout(this);
        box->setContentsMargins(12,15,12,12); box->setSpacing(1);
        auto caption=[&](QString name) {
            auto* title=new QLabel(name,this);
            title->setFont(type(font(),12,QFont::DemiBold)); title->setContentsMargins(12,0,0,0);
            title->setFixedHeight(31); box->addWidget(title);
        };
        caption("Library");
        all=new Shortcut("All previews",Chrome::Symbol::Grid,this);
        unseen=new Shortcut("New",Chrome::Symbol::Spark,this);
        inbox=new Shortcut("Incoming",Chrome::Symbol::Inbox,this);
        for(auto* control:{all,unseen,inbox})box->addWidget(control);
        box->addSpacing(16);
        caption("Projects");
        projects=new QListWidget(this);
        projects->setAccessibleName("Library projects");
        projects->setItemDelegate(new ProjectRow(projects));
        projects->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        projects->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        projects->setUniformItemSizes(true); projects->setMouseTracking(true);
        projects->viewport()->setCursor(Qt::PointingHandCursor);
        projects->setFrameShape(QFrame::NoFrame);
        projects->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(projects,&QListWidget::itemClicked,this,[this](QListWidgetItem* item) {
            if(choose)choose(item->data(Qt::UserRole).toString());
        });
        for(auto key:{Qt::Key_Return,Qt::Key_Enter}) {
            auto* open=new QShortcut(QKeySequence(key),projects);
            open->setContext(Qt::WidgetShortcut);
            connect(open,&QShortcut::activated,this,[this] {
                if(auto* item=projects->currentItem(); item && choose)choose(item->data(Qt::UserRole).toString());
            });
        }
        connect(projects,&QWidget::customContextMenuRequested,this,[this](QPoint at) {
            auto* item=projects->itemAt(at);
            if(item && organize && item->data(Qt::UserRole)!="@ungrouped")
                organize(item->data(Qt::UserRole).toString(),projects->viewport()->mapToGlobal(at));
        });
        box->addWidget(projects,1);
        jump=new QToolButton(this);
        jump->setIcon(Chrome::icon(Chrome::Symbol::Search));
        jump->setText(" Jump to…    Ctrl+K"); jump->setToolTip("Jump to a project or preview (Ctrl+K)");
        jump->setToolButtonStyle(Qt::ToolButtonTextBesideIcon); jump->setCursor(Qt::PointingHandCursor);
        jump->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed); jump->setFixedHeight(37);
        folders=new QToolButton(this); folders->setIcon(Chrome::icon(Chrome::Symbol::Folder));
        folders->setText(" Browse files"); folders->setToolTip("Browse folders and files (Ctrl+B)");
        folders->setToolButtonStyle(Qt::ToolButtonTextBesideIcon); folders->setCursor(Qt::PointingHandCursor);
        folders->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed); folders->setFixedHeight(37);
        box->addSpacing(10); box->addWidget(jump); box->addWidget(folders);
    }
    void restyle() {
        setStyleSheet(Theme::scrollBar()+QStringLiteral(R"(
            QFrame#libraryRail { background:%1; border:0; border-right:1px solid %2; }
            QListWidget { background:transparent; border:none; outline:none; }
            QLabel { color:palette(placeholder-text); }
            QToolButton { background:transparent; border:1px solid transparent; border-radius:8px; }
            QToolButton:hover { background:palette(midlight); }
            QToolButton:focus { border-color:palette(highlight); }
        )").arg(Theme::effective()=="dark"?"palette(alternate-base)":"palette(window)",Theme::effective()=="dark"?"#29292c":"#e7e7ea"));
    }
    void updateProjects(const QStringList& ids,const QJsonObject& metadata,const QHash<QString,int>& counts,
                        const QString& filter) {
        QSignalBlocker block(projects);
        int index=0,selected=-1;
        auto add=[&](const QString& id,const QString& label,bool nested) {
            auto* row=projects->item(index);
            if(!row)row=new QListWidgetItem(projects);
            if(row->data(Qt::UserRole)!=id) {
                row->setData(Qt::UserRole,id);
                row->setIcon(nested || id=="@ungrouped"?Chrome::icon(Chrome::Symbol::Folder):projectIcon(id));
            }
            row->setText(label); row->setToolTip(label);
            row->setData(Qt::UserRole+1,counts.value(id));
            row->setData(Qt::UserRole+2,nested);
            if(filter==id)selected=index;
            ++index;
        };
        // Keep the selected branch open when navigating between siblings in large libraries.
        const auto parent=metadata.value(filter).toObject()["parent"].toString();
        const auto expanded=parent.isEmpty()?filter:parent;
        for(const auto& id:ids) {
            const auto project=metadata.value(id).toObject();
            const auto root=project["parent"].toString();
            if(ids.size()>18 && !root.isEmpty() && root!=expanded)continue;
            add(id,project["label"].toString(),!root.isEmpty());
        }
        if(counts.value("@ungrouped"))add("@ungrouped","Ungrouped",false);
        while(projects->count()>index)delete projects->takeItem(index);
        if(projects->currentRow()!=selected || (selected>=0 && !projects->item(selected)->isSelected()))
            projects->setCurrentRow(selected);
    }
};
}
