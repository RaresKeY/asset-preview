#include "theme.h"
#include "preview_combo.h"
#include "project_grid.h"
#include "loading_label.h"
#include "project_identity.h"
#include <QComboBox>
#include <QCursor>
#include <QEvent>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QScrollBar>
#include <QSet>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
QString headerStyle() {
    return Theme::fields()+QStringLiteral(R"(
        QFrame#projectHeader {
            background:%1; border:1px solid palette(mid); border-bottom:none;
            border-top-left-radius:11px; border-top-right-radius:11px;
        }
        QComboBox { min-height:26px; border-radius:8px; }
        QComboBox:hover { background:palette(midlight); }
    )").arg(Theme::effective()=="dark"?"palette(alternate-base)":"palette(window)");
}
}
ProjectGrid::ProjectGrid(QWidget* parent):QScrollArea(parent),content(new QWidget) {
    // Embedded GL views need native scroll clipping here, but that requirement
    // must stop at this branch instead of promoting the shared canvas.
    setAttribute(Qt::WA_DontCreateNativeAncestors);
    emptyState=new QLabel("No projects to show\nAgents can create a project or send a preview to get started.",content);
    emptyState->setAlignment(Qt::AlignCenter); emptyState->setWordWrap(true);
    content->setBackgroundRole(QPalette::Base); content->setAutoFillBackground(true);
    setObjectName("projectGrid"); setFrameShape(QFrame::NoFrame); setWidget(content);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setAccessibleName("Project previews"); setAttribute(Qt::WA_Hover);
    verticalScrollBar()->setStyleSheet(Theme::scrollBar());
    connect(verticalScrollBar(),&QScrollBar::valueChanged,this,[this] {
        if (!isVisible()) return;
        if (hasNotifiedVisible && visibleIds()==notifiedVisible) return;
        syncLoading();
        schedule();
    });
}
void ProjectGrid::detach(Slot& slot) {
    const auto card=slot.card;
    slot.card.clear();
    if (!card) return;
    slot.body->removeWidget(card); card->hide();
}
void ProjectGrid::setProjects(const QJsonArray& items,int requested) {
    QStringList next;
    next.reserve(items.size());
    QSet<QString> nextSet;
    nextSet.reserve(items.size());
    for (const auto& value:items) {
        const auto id=value.toObject()["id"].toString();
        next.append(id);
        nextSet.insert(id);
    }
    bool structureChanged=(order!=next) || (density!=requested);
    for (auto it=panesById.begin();it!=panesById.end();) {
        if (nextSet.contains(it.key())) { ++it; continue; }
        structureChanged=true;
        const auto card=it->card;
        detach(it.value());
        // Only move a retired card when its pane is actually being deleted.
        // Reparenting an embedded GL image during an ordinary member switch
        // can recreate native ancestors and hide the scroll area's content.
        if (card) card->setParent(parentWidget());
        delete it->pane; it=panesById.erase(it);
    }
    order=std::move(next); density=requested;
    bool anyLabelDirty=false;
    for (const auto& value:items) {
        const auto item=value.toObject(); const auto id=item["id"].toString();
        auto it=panesById.find(id);
        const bool created=(it==panesById.end());
        if (created) {
            structureChanged=true;
            Slot slot; slot.pane=new QFrame(content); slot.pane->setObjectName("projectPane");
            slot.body=new QVBoxLayout(slot.pane); slot.body->setContentsMargins(0,0,0,0); slot.body->setSpacing(0);
            auto* bar=new QFrame(slot.pane); bar->setObjectName("projectHeader");
            auto* line=new QHBoxLayout(bar); line->setContentsMargins(9,6,6,6); line->setSpacing(6);
            slot.mark=new QLabel(bar); slot.mark->setPixmap(projectIcon(id).pixmap(20,20)); slot.mark->setFixedSize(20,20);
            slot.label=new QLabel(bar); slot.label->setTextFormat(Qt::PlainText); slot.label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            bar->setStyleSheet(headerStyle());
            auto labelFont=slot.label->font(); labelFont.setWeight(QFont::DemiBold); slot.label->setFont(labelFont);
            slot.choices=new PreviewComboBox(bar); slot.choices->setObjectName("projectMember"); slot.choices->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            slot.choices->setPlaceholderText("No previews");
            slot.choices->setMinimumContentsLength(2); slot.choices->setMinimumWidth(72); slot.choices->setMaximumWidth(310);
            slot.choices->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            line->addWidget(slot.mark); line->addWidget(slot.label,9); line->addWidget(slot.choices,11);
            slot.body->addWidget(bar);
            slot.empty=new LoadingLabel(slot.pane); slot.empty->setText("Waiting for a preview"); slot.empty->setAlignment(Qt::AlignCenter); slot.empty->setWordWrap(true);
            slot.body->addWidget(slot.empty,1); it=panesById.insert(id,slot);
            connect(slot.choices,&QComboBox::activated,this,[this,id](int index) {
                const auto found=panesById.constFind(id);
                if (found==panesById.cend()) return;
                const auto current=found->choices->itemData(index).toString();
                // A current change may destroy the sender's surrounding preview.
                QTimer::singleShot(0,this,[this,id,current] { if(chosen) chosen(id,current); });
            });
        }
        auto& slot=it.value(); const auto current=item["current"].toString();
        const bool currentChanged=(slot.current!=current);
        if (currentChanged) { detach(slot); slot.current=current; }
        const auto fullLabel=item["label"].toString();
        if (created || slot.labelText!=fullLabel) {
            slot.labelText=fullLabel;
            slot.label->setProperty("fullLabel",fullLabel);
            slot.label->setToolTip(fullLabel+"\n"+id);
            slot.choices->setAccessibleName("Current preview for "+fullLabel);
            slot.labelDirty=true;
            anyLabelDirty=true;
        }
        const QSignalBlocker blocker(slot.choices);
        const auto members=item["entries"].toArray();
        bool choicesChanged=slot.choicesEntries.size()!=members.size();
        if (!choicesChanged) {
            for (int at=0;at<members.size();++at) {
                const auto member=members[at].toObject();
                if (slot.choicesEntries[at].first!=member["id"].toString() ||
                    slot.choicesEntries[at].second!=member["label"].toString()) {
                    choicesChanged=true;
                    break;
                }
            }
        }
        if (choicesChanged) {
            slot.choicesEntries.clear();
            slot.choicesEntries.reserve(members.size());
            slot.choices->clear();
            for (const auto& asset:members) {
                const auto e=asset.toObject();
                const auto memberId=e["id"].toString();
                const auto memberLabel=e["label"].toString();
                slot.choicesEntries.append({memberId,memberLabel});
                slot.choices->addItem(memberLabel,memberId);
            }
        }
        const int currentIdx=slot.choices->currentIndex();
        const bool indexMatches=(currentIdx>=0)
            ? (currentIdx<slot.choicesEntries.size() && slot.choicesEntries[currentIdx].first==current)
            : (slot.choicesEntries.isEmpty() || current.isEmpty());
        if (created || choicesChanged || currentChanged || !indexMatches) {
            const int targetIndex=slot.choices->findData(current);
            if (currentIdx!=targetIndex) slot.choices->setCurrentIndex(targetIndex);
            const bool enabled=!id.isEmpty() && slot.choices->count()>0;
            if (slot.choices->isEnabled()!=enabled) slot.choices->setEnabled(enabled);
            const QString tip=id.isEmpty()
                ? QStringLiteral("Open individual ungrouped previews in Overview")
                : slot.choices->currentText();
            if (slot.choices->toolTip()!=tip) slot.choices->setToolTip(tip);
        }
        const QString emptyText=slot.current.isEmpty()
            ? QStringLiteral("Waiting for a preview")
            : QStringLiteral("Loading preview");
        if (slot.empty->text()!=emptyText) slot.empty->setText(emptyText);
        const bool showEmpty=!slot.card;
        if (slot.empty->isHidden()==showEmpty) slot.empty->setVisible(showEmpty);
        if (slot.pane->isHidden()) slot.pane->show();
    }
    if (structureChanged) layoutDirty=true;
    reflow();
    if (anyLabelDirty) {
        for (auto& slot:panesById) if (slot.labelDirty) updateLabel(slot);
    }
    syncLoading();
    if (isVisible()) {
        notifiedVisible=visibleIds();
        hasNotifiedVisible=true;
    }
}
void ProjectGrid::updateLabel(Slot& slot,bool force) {
    const int available=slot.label->width();
    if (!force && !slot.labelDirty && slot.elidedWidth==available) return;
    const QString elided=slot.label->fontMetrics().elidedText(slot.labelText,Qt::ElideRight,available);
    slot.elidedWidth=available;
    slot.labelDirty=false;
    if (slot.label->text()!=elided) slot.label->setText(elided);
}
void ProjectGrid::syncLoading() {
    if (!isVisible()) {
        for (auto& slot:panesById) static_cast<LoadingLabel*>(slot.empty)->setLoading(false);
        return;
    }
    const QRect visible(content->mapFrom(viewport(),QPoint()),viewport()->size());
    for (auto& slot:panesById)
        static_cast<LoadingLabel*>(slot.empty)->setLoading(!slot.current.isEmpty() && !slot.card && slot.pane->geometry().intersects(visible));
}
void ProjectGrid::reflow() {
    const int count=order.size(), width=std::max(1,viewport()->width()), height=std::max(1,viewport()->height());
    const bool visible=isVisible();
    // Skip full grid geometry/layout work when order, density, viewport size
    // and visible polish state are unchanged since the last reflow.
    if (!layoutDirty && layoutWidth==width && layoutHeight==height && layoutDensity==density && (!visible || layoutVisible)) return;
    const bool becameVisible=visible && !layoutVisible;
    const int requested=density?density:std::max(1,int(std::ceil(std::sqrt(count))));
    constexpr int gap=8;
    columns=std::clamp(requested,1,std::max(1,(width+gap)/(220+gap)));
    const int margin=std::clamp((width+gap-columns*(220+gap))/2,0,12);
    const int span=width-2*margin+gap;
    rows=std::max(1,(count+columns-1)/columns);
    const int visibleRows=density?density:rows;
    const int cellHeight=std::max(170,(height-gap*(visibleRows-1)-margin)/std::max(1,visibleRows));
    const QSize contentSize(width,std::max(height,rows*(cellHeight+gap)-gap+margin));
    if (content->size()!=contentSize) content->resize(contentSize);
    const QRect emptyRect=content->rect();
    if (emptyState->geometry()!=emptyRect) emptyState->setGeometry(emptyRect);
    const bool showEmpty=(count==0);
    if (emptyState->isHidden()==showEmpty) emptyState->setVisible(showEmpty);
    for (int i=0;i<count;++i) {
        const int left=(i%columns)*span/columns, right=(i%columns+1)*span/columns;
        const QRect target(margin+left,(i/columns)*(cellHeight+gap),std::max(1,right-left-gap),cellHeight);
        auto& slot=panesById[order[i]];
        const bool geometryChanged=slot.pane->geometry()!=target;
        if (geometryChanged) slot.pane->setGeometry(target);
        if (geometryChanged || slot.layoutDirty || becameVisible) {
            slot.body->activate();
            if (auto* header=slot.label->parentWidget()->layout()) header->activate();
            slot.layoutDirty=false;
        }
        updateLabel(slot,becameVisible || geometryChanged);
    }
    layoutWidth=width;
    layoutHeight=height;
    layoutDensity=density;
    layoutVisible=visible;
    layoutDirty=false;
}
QStringList ProjectGrid::visibleIds() const {
    QStringList ids;
    if (!isVisible()) return ids;
    const QRect visible(QPoint(0,verticalScrollBar()->value()),viewport()->size());
    for (const auto& id:order) {
        const auto it=panesById.constFind(id);
        if (it!=panesById.cend() && !it->current.isEmpty() && it->pane->geometry().intersects(visible)) ids.append(it->current);
    }
    return ids;
}
QString ProjectGrid::adjacentHovered(int delta) const {
    if (!isVisible()) return {};
    // Native scroll descendants can report a zero global origin on Qt/X11.
    // Use the stable top-level mapping and the same widget-tree offsets used
    // by describe(), so toolbar points cannot target the first project pane.
    const auto* top=window();
    const auto windowPosition=top->mapFromGlobal(QCursor::pos());
    const auto position=windowPosition-viewport()->mapTo(top,QPoint());
    if (!viewport()->rect().contains(position)) return {};
    const auto point=windowPosition-content->mapTo(top,QPoint());
    for (const auto& id:order) {
        const auto it=panesById.constFind(id);
        if (id.isEmpty() || it==panesById.cend() || !it->pane->geometry().contains(point)) continue;
        const int index=it->choices->currentIndex(), target=index+delta;
        if (index<0 || target<0 || target>=it->choices->count()) return {};
        return it->choices->itemData(target).toString();
    }
    return {};
}
void ProjectGrid::attach(const QString& id,QWidget* card) {
    for (auto& slot:panesById) if (slot.current==id) {
        // Promoting a mounted pane to a native window can hide it on Wayland.
        // Restore the pane before exposing its embedded GL surface.
        if (isVisible() && slot.pane->isHidden()) slot.pane->show();
        bool layoutChanged=false;
        if (slot.card!=card || card->parentWidget()!=slot.pane) {
            detach(slot);
            slot.card=card;
            slot.body->addWidget(card,1);
            layoutChanged=true;
        }
        static_cast<LoadingLabel*>(slot.empty)->setLoading(false);
        if (!slot.empty->isHidden()) { slot.empty->hide(); layoutChanged=true; }
        if (card->isHidden()) { card->show(); layoutChanged=true; }
        if (layoutChanged) slot.body->activate();
        return;
    }
}
QWidget* ProjectGrid::cardParent(const QString& id) const {
    for (const auto& slot:panesById) if (slot.current==id) return slot.pane;
    return nullptr;
}
void ProjectGrid::schedule() {
    if (pending) return;
    pending=true;
    QTimer::singleShot(0,this,[this] {
        pending=false;
        if (!isVisible()) return;
        const auto visible=visibleIds();
        if (hasNotifiedVisible && visible==notifiedVisible) return;
        notifiedVisible=visible;
        hasNotifiedVisible=true;
        if (viewportChanged) viewportChanged();
    });
}
void ProjectGrid::resizeEvent(QResizeEvent* e) {
    QScrollArea::resizeEvent(e);
    reflow();
    syncLoading();
    if (isVisible() && (!hasNotifiedVisible || visibleIds()!=notifiedVisible)) schedule();
}
void ProjectGrid::showEvent(QShowEvent* e) {
    QScrollArea::showEvent(e);
    reflow();
    syncLoading();
    if (!hasNotifiedVisible || visibleIds()!=notifiedVisible) schedule();
}
void ProjectGrid::hideEvent(QHideEvent* e) {
    QScrollArea::hideEvent(e);
    hasNotifiedVisible=false;
    notifiedVisible.clear();
    syncLoading();
}
void ProjectGrid::changeEvent(QEvent* e) {
    QScrollArea::changeEvent(e);
    if(e->type()==QEvent::PaletteChange) {
        for(auto& slot:panesById)slot.label->parentWidget()->setStyleSheet(headerStyle());
    }
    if (e->type()==QEvent::FontChange || e->type()==QEvent::StyleChange) {
        layoutDirty=true;
        for (auto& slot:panesById) { slot.labelDirty=true; slot.layoutDirty=true; slot.elidedWidth=-1; }
        reflow();
    }
}
QJsonObject ProjectGrid::describe(QWidget* window) const {
    QJsonArray panes;
    for (const auto& id:order) {
        const auto it=panesById.constFind(id);
        if (it==panesById.cend()) continue;
        const auto& slot=it.value(); const auto p=slot.pane->mapTo(window,QPoint());
        const auto c=slot.choices->mapTo(window,QPoint());
        panes.append(QJsonObject{{"project",id},{"current",slot.current},{"x",p.x()},{"y",p.y()},
            {"loading",slot.empty->property("loading").toBool()},
            {"width",slot.pane->width()},{"height",slot.pane->height()},
            {"choice",QJsonObject{{"x",c.x()},{"y",c.y()},{"width",slot.choices->width()},{"height",slot.choices->height()}}}});
    }
    return {{"visible",isVisible()},{"columns",columns},{"rows",rows},{"panes",panes},{"scroll_max",verticalScrollBar()->maximum()},{"scroll",verticalScrollBar()->value()}};
}
