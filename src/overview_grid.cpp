#include "chrome.h"
#include "overview_grid.h"
#include "thumbnail_queue.h"
#include "project_identity.h"
#include "theme.h"
#include <QPainterPath>
#include <QHash>
#include <QContextMenuEvent>
#include <QJsonArray>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <QToolTip>
#include <QToolButton>
#include <QTimer>
#include <algorithm>
#include <array>
#include <tuple>

namespace {
constexpr int Gap=13,HeadingInset=3,HeadingIconSize=30,HeadingActionGap=4;
constexpr int CaptionHeight=44,FilmCaptionHeight=30;
QRect imageWell(const QRect& tile,bool singleLine,bool bundle) {
    return tile.adjusted(3,bundle?12:3,-3,singleLine?-FilmCaptionHeight:-CaptionHeight);
}
class HeadingAction final : public QToolButton {
    bool close;
public:
    HeadingAction(QWidget* parent,bool close):QToolButton(parent),close(close) {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setText(close?"Close":"Gallery");
        setIcon(Chrome::icon(close?Chrome::Symbol::Close:Chrome::Symbol::Gallery));
        setAttribute(Qt::WA_Hover);
    }
    QSize sizeHint() const override {
        return {close?HeadingIconSize:fontMetrics().horizontalAdvance(text())+40,HeadingIconSize};
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        const auto pal=QApplication::palette();
        const bool danger=close && (underMouse() || isDown());
        p.setPen(hasFocus()?QPen(pal.color(QPalette::Highlight),1.5):QPen(Qt::NoPen));
        p.setBrush(danger?QColor(isDown()?"#772536":"#973349"):
                   underMouse()?pal.color(QPalette::Midlight):pal.color(QPalette::Base));
        p.drawRoundedRect(QRectF(rect()).adjusted(1,1,-1,-1),6,6);
        const bool iconOnly=close || width()<sizeHint().width();
        const int x=iconOnly?(width()-16)/2:9;
        const auto glyph=QStyle::visualRect(layoutDirection(),rect(),{x,(height()-16)/2,16,16});
        if(danger)Chrome::icon(Chrome::Symbol::Close,true).paint(&p,glyph);
        else icon().paint(&p,glyph);
        if(!iconOnly) {
            p.setPen(pal.color(underMouse()?QPalette::Text:QPalette::PlaceholderText));
            p.drawText(QStyle::visualRect(layoutDirection(),rect(),rect().adjusted(30,0,-6,0)),
                       Qt::AlignLeading|Qt::AlignVCenter,text());
        }
    }
};

QString kindPlaceholder(const QString& kind) {
    if(kind==QLatin1String("image"))return QStringLiteral("Image");
    if(kind==QLatin1String("model"))return QStringLiteral("3D");
    if(kind==QLatin1String("material"))return QStringLiteral("Material");
    if(kind==QLatin1String("audio"))return QStringLiteral("Audio");
    if(kind==QLatin1String("video"))return QStringLiteral("Video");
    if(kind==QLatin1String("file"))return QStringLiteral("File");
    if(kind==QLatin1String("selection"))return QStringLiteral("Selection");
    return QStringLiteral("Graph");
}
}
OverviewGrid::OverviewGrid(preview::PreviewCache* store,const QString& jobDirectory,QWidget* parent,bool choose):QAbstractScrollArea(parent),cache(store),selectionOnly(choose),queue(choose?nullptr:new ThumbnailQueue(store,jobDirectory,this)) {
    setObjectName("overviewGrid"); setFrameShape(QFrame::NoFrame);
    verticalScrollBar()->setStyleSheet(Theme::scrollBar());
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::StrongFocus); setAccessibleName("All open previews");
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent); viewport()->setMouseTracking(true);
    emptyAction=new QToolButton(viewport());
    emptyAction->hide();
    emptyAction->setFocusPolicy(Qt::StrongFocus);
    emptyAction->setCursor(Qt::PointingHandCursor);
    emptyAction->setStyleSheet(R"(
        QToolButton { color:palette(text); background:palette(button); border:1px solid palette(mid); border-radius:9px; }
        QToolButton:hover { color:palette(highlight); border-color:palette(highlight); }
        QToolButton:focus { border:2px solid palette(highlight); }
        QToolButton:pressed { background:palette(midlight); }
    )");
    if(queue) {
        queue->keyFor=[this](const QString& id) { return keyFor?keyFor(id):QString(); };
        queue->configFor=[this](const QString& id) { return configFor?configFor(id):QJsonObject{}; };
        queue->changed=[this](const QString& id,const QString& key) {
            if(thumbnailChanged)thumbnailChanged(id);
            if(!isVisible())return;
            const int i=itemIndex.value(id,-1);
            if(i>=0 && i<tiles.size() && tile(i).intersects(viewport()->rect())) {
                const auto it=keys.find(id);
                if(it==keys.end() || it.value()!=key) { keys.insert(id,key); syncProtectedThumbnails(); }
                viewport()->update(paintArea(i));
            }
        };
        queue->activityChanged=[this] { thumbnailState(); };
        queue->sourcesChanged=[this] { if(viewportChanged)viewportChanged(); };
    }
    spinner.setTimerType(Qt::PreciseTimer); spinner.setInterval(16);
    connect(&spinner,&QTimer::timeout,this,[this] {
        const auto viewRect=viewport()->rect();
        for(const auto& id:loading) {
            const int i=itemIndex.value(id,-1);
            if(i<0 || i>=tiles.size())continue;
            const auto damage=spinnerRect(i).toAlignedRect().adjusted(-2,-2,2,2);
            if(damage.intersects(viewRect))viewport()->update(damage);
        }
    });
    connect(verticalScrollBar(),&QScrollBar::valueChanged,this,[this] {
        if(reflowing)return;
        updateHover(hoverPosition); pruneKeys(false); syncDemand(); if(viewportChanged)viewportChanged();
    });
}
OverviewGrid::~OverviewGrid() {
    if(queue) { queue->changed={}; queue->activityChanged={}; queue->sourcesChanged={}; delete queue; }
    if(cache)cache->setProtectedThumbnails({},this);
}
int OverviewGrid::columns() const { return layoutColumns; }
QRect OverviewGrid::tile(int i) const {
    return tiles.value(i).translated(0,-verticalScrollBar()->value());
}
QRect OverviewGrid::paintArea(int i) const {
    // Antialiased strokes can touch physical pixels outside the logical tile,
    // especially at fractional scale. Every partial invalidation must cover them.
    return tile(i).adjusted(-2,-2,2,2);
}
QRectF OverviewGrid::spinnerRect(int i) const {
    const auto imageArea=imageWell(tile(i),compact || projectCards,items.value(i).bundleSize);
    return QRectF(imageArea.right()-20,imageArea.bottom()-20,14,14);
}
QRect OverviewGrid::checkbox(int i) const {
    const auto r=tile(i);
    return {r.right()-28,r.bottom()-(compact?28:36),28,28};
}
std::pair<int,int> OverviewGrid::visibleTileRange(const QRect& area,int margin) const {
    if(rows.isEmpty() || area.isEmpty())return {0,0};
    const int scrollY=verticalScrollBar()->value();
    const int minY=area.top()+scrollY-margin;
    const int maxY=area.bottom()+scrollY+margin;
    const auto first=std::lower_bound(rows.cbegin(),rows.cend(),minY,[](const Row& row,int y) { return row.bottom<y; });
    if(first==rows.cend() || first->top>maxY)return {0,0};
    const auto end=std::upper_bound(first,rows.cend(),maxY,[](int y,const Row& row) { return y<row.top; });
    return {first->start,std::min<int>((end-1)->end,int(items.size()))};
}
std::pair<int,int> OverviewGrid::visibleHeadingRange(const QRect& area) const {
    if(headings.isEmpty() || area.isEmpty())return {0,0};
    const int scrollY=verticalScrollBar()->value();
    const int minY=area.top()+scrollY;
    const int maxY=area.bottom()+scrollY;
    const auto first=std::lower_bound(headings.cbegin(),headings.cend(),minY,[](const Heading& heading,int y) { return heading.rect.bottom()<y; });
    if(first==headings.cend() || first->rect.top()>maxY)return {0,0};
    const auto end=std::upper_bound(first,headings.cend(),maxY,[](int y,const Heading& heading) { return y<heading.rect.top(); });
    return {int(first-headings.cbegin()),int(end-headings.cbegin())};
}
int OverviewGrid::tileAt(QPoint position) const {
    if(rows.isEmpty())return -1;
    const int x=position.x();
    const int y=position.y()+verticalScrollBar()->value();
    const auto rowIt=std::lower_bound(rows.cbegin(),rows.cend(),y,[](const Row& row,int value) { return row.bottom<value; });
    if(rowIt==rows.cend() || rowIt->top>y)return -1;
    const auto begin=tiles.cbegin()+rowIt->start;
    const auto end=tiles.cbegin()+std::min<int>(rowIt->end,int(tiles.size()));
    const auto tileIt=std::lower_bound(begin,end,x,[](const QRect& rect,int value) { return rect.right()<value; });
    if(tileIt==end)return -1;
    return tileIt->contains(x,y)?int(tileIt-tiles.cbegin()):-1;
}
int OverviewGrid::headingAt(QPoint position) const {
    if(headings.isEmpty())return -1;
    const int x=position.x();
    const int y=position.y()+verticalScrollBar()->value();
    const auto it=std::lower_bound(headings.cbegin(),headings.cend(),y,[](const Heading& heading,int value) { return heading.rect.bottom()<value; });
    for(auto h=it;h!=headings.cend() && h->rect.top()<=y;++h)
        if(h->rect.contains(x,y))return int(h-headings.cbegin());
    return -1;
}
void OverviewGrid::rebuildItemIndex() {
    itemIndex.clear();
    itemIndex.reserve(items.size());
    for(int i=0;i<items.size();++i)itemIndex.insert(items[i].id,i);
}
void OverviewGrid::invalidateTextCache() {
    tileTextCache.clear();
    headingTextCache.clear();
}
void OverviewGrid::setMarked(const QSet<QString>& ids) {
    if (checked==ids) return;
    checked=ids; viewport()->update();
}
void OverviewGrid::setItems(QList<Item> next,const QString& id,bool groups,bool onlyUnviewed,bool onlyIncoming,bool home) {
    bundleHome=home;
    if (unviewedOnly!=onlyUnviewed || incomingOnly!=onlyIncoming) viewport()->update();
    unviewedOnly=onlyUnviewed;
    incomingOnly=onlyIncoming;
    allItems=std::move(next);
    applyItems(id,groups);
}
void OverviewGrid::setSearchText(const QString& text,const QString& selected) {
    const auto phrase=text.simplified().toCaseFolded();
    if (searchPhrase==phrase) return;
    searchPhrase=phrase;
    applyItems(searching()?QString():selected,grouped);
    verticalScrollBar()->setValue(0);
    viewport()->update();
}
QStringList OverviewGrid::itemIds() const {
    QStringList ids;
    ids.reserve(items.size());
    for (const auto& item:items) if(!item.bundleSize) ids.append(item.id);
    return ids;
}
void OverviewGrid::applyItems(const QString& id,bool groups) {
    QList<Item> next;
    QString target=id;
    const bool collapse=bundleHome && groups && !searching() && !unviewedOnly && !incomingOnly;
    if (collapse) {
        // A root Gallery also contains its subgroups. Count exactly what opens.
        struct Summary { int size=0; bool viewed=true; };
        QHash<QString,Summary> totals;
        for(const auto& item:allItems) {
            auto include=[&](const QString& project) {
                auto& summary=totals[project];
                ++summary.size;
                summary.viewed &= item.viewed;
            };
            include(item.project);
            if(!item.parent.isEmpty())include(item.parent);
        }
        for(int i=0;i<allItems.size();) {
            const auto& first=allItems[i];
            int end=i+1;
            while(end<allItems.size() && allItems[end].project==first.project)++end;
            if(first.project.isEmpty() || end==i+1) {
                for(;i<end;++i)next.append(allItems[i]);
                continue;
            }
            auto cover=first;
            const auto summary=totals.value(first.project);
            cover.bundleSize=summary.size;
            cover.viewed=summary.viewed;
            cover.label=summary.size>end-i?"All "+first.projectLabel:first.projectLabel;
            next.append(cover);
            for(;i<end;++i)if(allItems[i].id==id)target=cover.id;
        }
    } else if (!searching()) next=allItems;
    else {
        const auto words=searchPhrase.split(' ');
        auto containsWords=[&](const QString& text) {
            return std::all_of(words.begin(),words.end(),[&](const QString& word) { return text.contains(word); });
        };
        struct Match { std::tuple<int,bool,bool,bool,bool> rank; int index; };
        QList<Match> matches;
        int groupStart=0;
        for (int i=0;i<allItems.size();++i) {
            const auto& item=allItems[i];
            if (groups && i>0 && allItems[i-1].project!=item.project) groupStart=i;
            const auto name=item.label.toCaseFolded(), key=item.id.toCaseFolded();
            const auto identity=name+' '+key;
            const auto metadata=QStringList{item.path,item.kind,item.projectLabel,item.project,item.parentLabel,item.parent}.join(' ').toCaseFolded();
            if (!containsWords(identity+' '+metadata)) continue;
            // Keep project order, then prefer exact names/IDs, prefixes and identity-only matches.
            matches.append({{groupStart,name!=searchPhrase && key!=searchPhrase,!name.startsWith(searchPhrase),
                             !key.startsWith(searchPhrase),!containsWords(identity)},i});
        }
        std::stable_sort(matches.begin(),matches.end(),[](const Match& a,const Match& b) { return a.rank<b.rank; });
        next.reserve(matches.size());
        for (const auto& match:matches) next.append(allItems[match.index]);
    }
    if (unviewedOnly) next.removeIf([](const Item& item) { return item.viewed; });
    const bool changed=grouped!=groups || bundled!=collapse || items!=next;
    bundled=collapse;
    grouped=groups;
    if (changed) {
        QSet<QString> surviving; surviving.reserve(next.size());
        for(const auto& item:next)surviving.insert(item.id);
        const auto anchor=scrollAnchor(surviving);
        QHash<QString,QString> retained;
        if(!keys.isEmpty()) {
            retained.reserve(std::min<int>(keys.size(),next.size()));
            for (const auto& item:next) {
                const auto it=itemIndex.constFind(item.id);
                if (it!=itemIndex.cend()) {
                    const auto& previous=items[*it];
                    const auto keyIt=keys.constFind(item.id);
                    if (keyIt!=keys.cend() && item.path==previous.path && item.kind==previous.kind)
                        retained.insert(item.id,*keyIt);
                }
            }
        }
        items=std::move(next); rebuildItemIndex(); keys=std::move(retained);
        hover=-1; invalidateTextCache(); reflow(anchor);
    } else if(items.isEmpty())layoutEmptyAction();
    if (!itemIndex.contains(target)) target=items.isEmpty()?QString():items.first().id;
    if(queue && !hasWarmItems) {
        QList<ThumbnailQueue::Item> targets; targets.reserve(items.size());
        for(const auto& item:items)targets.append({item.id,item.path,item.kind});
        queue->setItems(targets);
    }
    select(target); syncDemand();
}
void OverviewGrid::select(const QString& id,bool reveal) {
    const auto previous=current;
    const int idx=id.isEmpty()?-1:itemIndex.value(id,-1);
    if (id.isEmpty() || idx>=0) current=id;
    if (reveal && idx>=0 && idx<tiles.size()) {
        const auto r=tile(idx);
        // A newly mounted Gallery can still be shorter than one tile.
        // Align the top until there's room to reveal the entire selection.
        if (r.top()<0 || viewport()->height()<r.height()+2*Gap)
            verticalScrollBar()->setValue(verticalScrollBar()->value()+r.top()-Gap);
        else if (r.bottom()>viewport()->height()) verticalScrollBar()->setValue(verticalScrollBar()->value()+r.bottom()-viewport()->height()+Gap);
    }
    if(previous!=current) { updateTile(previous); updateTile(current); }
}
void OverviewGrid::updateTile(const QString& id) {
    if(id.isEmpty())return;
    const int i=itemIndex.value(id,-1);
    if(i<0 || i>=tiles.size())return;
    const auto area=paintArea(i);
    if(area.intersects(viewport()->rect()))viewport()->update(area);
}
OverviewGrid::ScrollAnchor OverviewGrid::scrollAnchor(const QSet<QString>& surviving) const {
    const auto viewRect=viewport()->rect();
    const auto [first,end]=visibleTileRange(viewRect);
    for(int i=first;i<end && i<tiles.size();++i) {
        const auto r=tile(i);
        if((surviving.isEmpty() || surviving.contains(items[i].id)) && r.intersects(viewRect))
            return {items[i].id,r.top()};
    }
    return {};
}
void OverviewGrid::setThumbnailStep(int step) {
    if(thumbnailStep==step)return;
    const auto anchor=scrollAnchor();
    thumbnailStep=std::clamp(step,0,8);
    if(!compact) {
        invalidateTextCache(); reflow(anchor); syncDemand();
        if(viewportChanged)viewportChanged();
    }
}
void OverviewGrid::setCompact(bool value) {
    if(compact==value)return;
    const auto anchor=scrollAnchor(); compact=value;
    setAccessibleName(value?"Gallery thumbnails":"All open previews");
    reflow(anchor); syncDemand();
}
void OverviewGrid::reflow(const ScrollAnchor& anchor) {
    const int Gap=compact?8:thumbnailStep<2?10 : ::Gap;
    // A library of standalone project covers can share a row without
    // detaching a heading from any of its siblings.
    if(reflowing)return;
    projectCards=bundled && !compact && !items.isEmpty() &&
        std::all_of(items.cbegin(),items.cend(),[](const Item& item) {
            return item.bundleSize>0 && item.parent.isEmpty();
        });
    const int tileWidth=compact?170:std::array{120,144,170,190,240,284,340,404,480}[thumbnailStep];
    const int headingHeight=compact?26:HeadingIconSize+2*HeadingInset;
    const QScopedValueRollback guard(reflowing,true);
    QHash<QString,int> preservedSlots;
    preservedSlots.reserve(activeHeadingIndices.size());
    for(const int h:activeHeadingIndices) {
        if(h>=0 && h<headings.size() && headings[h].buttonSlot>=0) {
            const int slotIndex=headings[h].buttonSlot;
            headings[h].buttonSlot=-1;
            if(!preservedSlots.contains(headings[h].id)) {
                preservedSlots.insert(headings[h].id,slotIndex);
            } else {
                auto& slot=headingButtonPool[slotIndex];
                slot.inUse=false;
                slot.gallery->hide();
                slot.close->hide();
            }
        }
    }
    activeHeadingIndices.clear();
    QSize extent;
    do {
        extent=viewport()->size();
        int cols=std::max(1,(extent.width()-Gap)/(tileWidth+Gap));
        // Keep two candidates side by side while both fit the small tile size.
        if (selectionOnly && extent.width()>=2*144+3*Gap) cols=std::max(2,cols);
        if(projectCards && items.size()<cols && extent.width()<=items.size()*500)
            cols=int(items.size());
        const int available=std::max(cols,extent.width()-Gap*(cols+1));
        const int TileHeight=(compact || projectCards?FilmCaptionHeight:CaptionHeight)+
            std::clamp(qRound((available/cols-6)*(compact?.45:.56)),60,compact && incomingOnly?62:320)+(bundled?10:3);
        QList<QRect> nextTiles; QList<Row> nextRows; QList<Heading> nextHeadings;
        nextTiles.reserve(items.size());
        nextRows.reserve((items.size()+cols-1)/cols);
        int y=8,col=0; QString previous,previousRoot; bool first=true;
        for(const auto& item:items) {
            const bool nestedBundle=bundled && !item.parent.isEmpty();
            const auto section=nestedBundle?item.parent:item.project;
            if(projectCards) {
                if(!col)y+=headingHeight+4;
            } else if(grouped && (first || section!=previous) && !(compact && items.first().project==items.last().project)) {
                if(col) { y+=TileHeight+Gap; col=0; }
                const auto root=item.parent.isEmpty()?item.project:item.parent;
                if(!nestedBundle && !item.parent.isEmpty() && (first || root!=previousRoot)) {
                    nextHeadings.append({root,item.parentLabel,QRect(Gap,y,std::max(1,extent.width()-2*Gap),headingHeight)}); y+=headingHeight+4;
                }
                const int indent=section==root?0:18;
                nextHeadings.append({section,nestedBundle?item.parentLabel:item.projectLabel,QRect(Gap+indent,y,std::max(1,extent.width()-2*Gap-indent),headingHeight),indent!=0}); y+=headingHeight+4;
                previousRoot=root;
            }
            // Divide edges, so rounding remainder is distributed across columns.
            const int left=Gap+col*Gap+col*available/cols;
            const int right=Gap+col*Gap+(col+1)*available/cols;
            const int tileIdx=int(nextTiles.size());
            const QRect rect(left,y,right-left,TileHeight);
            if(projectCards)
                nextHeadings.append({section,item.projectLabel,QRect(left,y-headingHeight-4,rect.width(),headingHeight)});
            nextTiles.append(rect);
            if(col==0)nextRows.append({tileIdx,tileIdx+1,rect.top(),rect.bottom()});
            else {
                auto& row=nextRows.back();
                row.end=tileIdx+1;
                row.top=std::min(row.top,rect.top());
                row.bottom=std::max(row.bottom,rect.bottom());
            }
            if(++col==cols) { col=0; y+=TileHeight+Gap; }
            previous=section; first=false;
        }
        if(col)y+=TileHeight+Gap;
        tiles=std::move(nextTiles); rows=std::move(nextRows); headings=std::move(nextHeadings); layoutColumns=cols;
        verticalScrollBar()->setPageStep(extent.height());
        verticalScrollBar()->setSingleStep(std::max(16,fontMetrics().height()+Gap));
        verticalScrollBar()->setRange(0,std::max(0,y-extent.height()));
        // Showing/hiding the vertical bar can synchronously resize the viewport.
        // Commit one consistent geometry before publishing demand or painting.
    } while(extent!=viewport()->size());
    if(!anchor.id.isEmpty()) {
        const int i=itemIndex.value(anchor.id,-1);
        if(i>=0 && i<tiles.size())verticalScrollBar()->setValue(tiles[i].top()-anchor.top);
    }
    invalidateTextCache();
    updateHover(hoverPosition);
    layoutEmptyAction();
    syncHeadingButtons(&preservedSlots);
    pruneKeys(true);
    // Reflow can move every tile/header, including inside an existing viewport.
    viewport()->update();
}
void OverviewGrid::layoutEmptyAction() {
    if(selectionOnly || !items.isEmpty() || viewport()->height()<210 || viewport()->width()<140) {
        emptyAction->hide(); return;
    }
    const auto label=searching()?"Clear search":unviewedOnly || incomingOnly?"Clear filters":"Open files…";
    emptyAction->setText(label);
    emptyAction->setAccessibleName(label);
    const auto center=viewport()->rect().center();
    const int w=std::min(viewport()->width()-8,std::max(124,emptyAction->fontMetrics().horizontalAdvance(label)+28));
    emptyAction->setGeometry(center.x()-w/2,center.y()+48,w,36);
    emptyAction->show();
}
void OverviewGrid::syncHeadingButtons(const QHash<QString,int>* preservedSlots) {
    const auto viewRect=viewport()->rect();
    const int scrollY=verticalScrollBar()->value();
    const auto [firstH,endH]=compact?std::pair<int,int>{0,0}:visibleHeadingRange(viewRect);
    if(preservedSlots) {
        auto reusable=*preservedSlots;
        for(int h=firstH;h<endH;++h) {
            if(!headings[h].rect.translated(0,-scrollY).intersects(viewRect))continue;
            if(const auto it=reusable.find(headings[h].id); it!=reusable.end()) {
                headings[h].buttonSlot=it.value();
                activeHeadingIndices.append(h);
                reusable.erase(it);
            }
        }
        for(const int slotIndex:reusable) {
            auto& slot=headingButtonPool[slotIndex];
            slot.inUse=false;
            slot.gallery->hide();
            slot.close->hide();
        }
    } else {
        int write=0;
        for(int i=0;i<activeHeadingIndices.size();++i) {
            const int h=activeHeadingIndices[i];
            if(h>=firstH && h<endH && headings[h].rect.translated(0,-scrollY).intersects(viewRect)) {
                activeHeadingIndices[write++]=h;
            } else {
                const int slotIndex=headings[h].buttonSlot;
                if(slotIndex>=0) {
                    auto& slot=headingButtonPool[slotIndex];
                    slot.inUse=false;
                    slot.gallery->hide();
                    slot.close->hide();
                    headings[h].buttonSlot=-1;
                }
            }
        }
        activeHeadingIndices.resize(write);
    }
    auto acquireSlot=[this]() -> int {
        for(int i=0;i<headingButtonPool.size();++i)
            if(!headingButtonPool[i].inUse)return i;
        const int slotIndex=int(headingButtonPool.size());
        HeadingButtonSlot slot;
        auto* button=new HeadingAction(viewport(),false);
        button->setObjectName("overviewGalleryButton");
        connect(button,&QToolButton::clicked,this,[this,slotIndex] {
            const auto id=headingButtonPool[slotIndex].headingId;
            // Layout navigation may reparent this viewport and remove headers.
            QTimer::singleShot(0,this,[this,id] { if(galleryRequested)galleryRequested(id); });
        });
        auto* closeButton=new HeadingAction(viewport(),true);
        closeButton->setObjectName("overviewCloseGroupButton");
        connect(closeButton,&QToolButton::clicked,this,[this,slotIndex] {
            const auto id=headingButtonPool[slotIndex].headingId;
            QTimer::singleShot(0,this,[this,id] { if(closeGroupRequested)closeGroupRequested(id); });
        });
        slot.gallery=button;
        slot.close=closeButton;
        slot.galleryWidth=button->sizeHint().width();
        headingButtonPool.append(slot);
        return slotIndex;
    };
    for(int h=firstH;h<endH;++h) {
        auto& heading=headings[h];
        const auto r=heading.rect.translated(0,-scrollY);
        if(!r.intersects(viewRect))continue;
        int slotIndex=heading.buttonSlot;
        bool newlyBound=false;
        if(slotIndex<0) {
            slotIndex=acquireSlot();
            heading.buttonSlot=slotIndex;
            headingButtonPool[slotIndex].inUse=true;
            activeHeadingIndices.append(h);
            newlyBound=true;
        }
        auto& slot=headingButtonPool[slotIndex];
        if(newlyBound || slot.headingId!=heading.id || slot.label!=heading.label) {
            slot.headingId=heading.id;
            slot.label=heading.label;
            slot.gallery->setAccessibleName("View "+heading.label+" in Gallery");
            slot.gallery->setToolTip("View "+heading.label+" in Gallery");
            slot.close->setAccessibleName("Close "+heading.label);
            slot.close->setToolTip("Close all previews in "+heading.label+"; keep files");
        }
        if(slot.galleryWidth<0)slot.galleryWidth=slot.gallery->sizeHint().width();
        const int width=std::max(1,std::min(r.width()<360?HeadingIconSize:slot.galleryWidth,r.width()-HeadingIconSize-HeadingActionGap));
        const QRect closeRect(r.right()-HeadingIconSize+1,r.top()+HeadingInset,HeadingIconSize,HeadingIconSize);
        const QRect galleryRect(closeRect.x()-HeadingActionGap-width,r.top()+HeadingInset,width,HeadingIconSize);
        if(slot.close->geometry()!=closeRect)slot.close->setGeometry(closeRect);
        if(slot.gallery->geometry()!=galleryRect)slot.gallery->setGeometry(galleryRect);
        if(slot.gallery->isHidden())slot.gallery->setVisible(true);
        if(slot.close->isHidden())slot.close->setVisible(true);
    }
}
QStringList OverviewGrid::visibleIds() const {
    const auto viewRect=viewport()->rect();
    const auto [first,end]=visibleTileRange(viewRect);
    QStringList ids;
    ids.reserve(end-first);
    for (int i=first;i<end;++i) if (tile(i).intersects(viewRect)) ids.append(items[i].id);
    return ids;
}
void OverviewGrid::pruneKeys(bool forceSync) {
    // Sources are watched only while visible; validate them anew on return.
    bool changed=false;
    if(!keys.isEmpty()) {
        const auto viewRect=viewport()->rect();
        const auto [first,end]=visibleTileRange(viewRect);
        for (auto it=keys.begin();it!=keys.end();) {
            const int idx=itemIndex.value(it.key(),-1);
            if (idx<first || idx>=end || !tile(idx).intersects(viewRect)) { it=keys.erase(it); changed=true; }
            else ++it;
        }
    }
    if(changed || forceSync)syncProtectedThumbnails();
}
void OverviewGrid::syncProtectedThumbnails() {
    if(!cache)return;
    QSet<QString> protectedKeys;
    if(isVisible()) {
        protectedKeys.reserve(keys.size());
        for(const auto& key:keys)if(!key.isEmpty())protectedKeys.insert(key);
    }
    cache->setProtectedThumbnails(protectedKeys,this);
}
void OverviewGrid::paintEvent(QPaintEvent* event) {
    QPainter p(viewport()); p.setRenderHint(QPainter::Antialiasing);
    const auto pal=QApplication::palette();
    const auto accent=pal.color(QPalette::Highlight);
    const auto text=pal.color(QPalette::WindowText);
    const auto muted=pal.color(QPalette::PlaceholderText);
    const auto canvas=pal.color(compact?QPalette::AlternateBase:QPalette::Base);
    p.fillRect(viewport()->rect(),canvas);
    if (items.isEmpty()) {
        QString message="Drop files here";
        if (selectionOnly || searching()) message="No matching previews";
        else if (unviewedOnly) message="No new previews";
        else if (incomingOnly) message="No incoming previews";
        const auto center=viewport()->rect().center();
        const bool filtered=selectionOnly || searching() || unviewedOnly || incomingOnly;
        if(viewport()->height()>170) {
            if(filtered) Chrome::icon(Chrome::Symbol::Search).paint(&p,QRect(center.x()-21,center.y()-70,42,42));
            else QIcon(":/icon.svg").paint(&p,QRect(center.x()-32,center.y()-87,64,64));
        }
        auto heading=font(); heading.setWeight(QFont::Bold); heading.setPixelSize(compact?15:21);
        p.setFont(heading); p.setPen(text);
        p.drawText(viewport()->rect(),Qt::AlignCenter,message);
        p.setFont(font()); p.setPen(muted);
        const auto hint=filtered?(compact?"Try another filter":"Try a different search or filter"):
            compact?"Browse with Ctrl+O":"Choose files or press Ctrl+O";
        p.drawText(viewport()->rect().translated(0,25),Qt::AlignCenter,
                   p.fontMetrics().elidedText(hint,Qt::ElideRight,viewport()->width()-8));
        return;
    }
    const auto dirtyRegion=event->region();
    const auto dirtyBounds=dirtyRegion.boundingRect();
    if(dirtyBounds.isEmpty())return;
    const bool singleDirtyRect=dirtyRegion.rectCount()<=1;
    const int scrollY=verticalScrollBar()->value();
    const auto baseFont=p.font();

    const auto [firstH,endH]=visibleHeadingRange(dirtyBounds);
    if(firstH<endH) {
        auto nestedHeadingFont=baseFont; nestedHeadingFont.setWeight(QFont::DemiBold);
        auto topHeadingFont=nestedHeadingFont;
        topHeadingFont.setPixelSize(compact?14:17); topHeadingFont.setWeight(QFont::DemiBold);
        const QFontMetrics nestedHeadingFm(nestedHeadingFont);
        const QFontMetrics topHeadingFm(topHeadingFont);
        for (int h=firstH;h<endH;++h) {
            const auto& heading=headings[h];
            const auto r=heading.rect.translated(0,-scrollY);
            if (!dirtyBounds.intersects(r) || (!singleDirtyRect && !dirtyRegion.intersects(r))) continue;
            projectIcon(heading.id).paint(&p,QRect(r.left(),r.center().y()-10,21,21));
            const auto* button=heading.buttonSlot>=0?headingButtonPool[heading.buttonSlot].gallery:nullptr;
            const int reserve=!compact && button?r.right()-button->x()+1+HeadingActionGap:0;
            const bool topLevel=!compact && !heading.nested;
            p.setFont(topLevel?topHeadingFont:nestedHeadingFont);
            p.setPen(text);
            const int availWidth=std::max(0,r.width()-30-reserve);
            if(headingTextCache.size()>128 && !headingTextCache.contains(h))headingTextCache.clear();
            auto& cached=headingTextCache[h];
            if(cached.first!=availWidth) {
                cached.first=availWidth;
                cached.second=(topLevel?topHeadingFm:nestedHeadingFm).elidedText(heading.label,Qt::ElideRight,availWidth);
            }
            p.drawText(r.adjusted(27,0,-reserve,0),Qt::AlignVCenter,cached.second);
        }
    }

    const auto [firstT,endT]=visibleTileRange(dirtyBounds,2);
    bool missingVisible=false;
    if(firstT<endT) {
        const bool dark=pal.color(QPalette::Base).lightness()<128;
        const auto edge=dark?QColor(255,255,255,24):QColor(0,0,0,25);
        const auto wellColor=dark?QColor("#232326"):QColor("#eaeaed");
        const QColor unseen=accent;
        const QPen spinnerPen(accent,2,Qt::SolidLine,Qt::RoundCap);
        auto titleFont=baseFont; titleFont.setWeight(QFont::DemiBold);
        titleFont.setPixelSize(compact || thumbnailStep<2?13:14);
        const QFontMetrics titleFm(titleFont);
        auto subtitleFont=baseFont; subtitleFont.setWeight(QFont::Normal); subtitleFont.setPixelSize(12);
        const QFontMetrics subtitleFm(subtitleFont);
        auto placeholderFont=subtitleFont; placeholderFont.setWeight(QFont::DemiBold);
        const qint64 elapsed=loading.isEmpty()?0:(spinClock.isValid()?spinClock.elapsed():0);

        for (int i=firstT;i<endT;++i) {
            const auto r=tiles[i].translated(0,-scrollY);
            const auto area=r.adjusted(-2,-2,2,2);
            if (!dirtyBounds.intersects(area) || (!singleDirtyRect && !dirtyRegion.intersects(area))) continue;
            const auto& item=items[i]; const bool active=item.id==current;
            const bool hot=hover==i;
            const bool marked=checked.contains(item.id);
            const auto imageArea=imageWell(r,compact || projectCards,item.bundleSize);
            const auto radius=compact?8:11;
            const QRectF frame=QRectF(imageArea).adjusted(-2,-2,2,2);
            if(item.bundleSize) {
                p.setPen(Qt::NoPen);
                p.setBrush(pal.color(QPalette::Mid));
                p.drawRoundedRect(frame.adjusted(13,-7,-13,-14),9,9);
                p.setBrush(pal.color(QPalette::PlaceholderText));
                p.drawRoundedRect(frame.adjusted(7,-3,-7,-12),10,10);
            }
            QPainterPath well;
            well.addRoundedRect(imageArea,radius,radius);
            p.fillPath(well,wellColor);
            const auto key=keys.value(item.id);
            auto image=cache->peekThumbnail(key);
            if(!image.isNull() && item.kind=="image") {
                const auto detail=cache->peekDetail(key);
                if(!detail.isNull())image=detail;
            }
            if (!image.isNull()) {
                const auto size=image.size().scaled(imageArea.size(),item.bundleSize?Qt::KeepAspectRatioByExpanding:Qt::KeepAspectRatio);
                const QRect targetRect(QPoint(imageArea.x()+(imageArea.width()-size.width())/2,
                                              imageArea.y()+(imageArea.height()-size.height())/2),size);
                const bool pixelArt=item.kind==QLatin1String("image") && image.width()<160 && image.height()<160 &&
                    size.width()>=image.width() && size.height()>=image.height();
                p.setRenderHint(QPainter::SmoothPixmapTransform,!pixelArt);
                p.save();
                p.setClipPath(well,Qt::IntersectClip);
                if(!item.bundleSize && size!=imageArea.size())p.fillRect(imageArea,dark?QColor("#09090a"):QColor("#efeff1"));
                p.drawImage(targetRect,image);
                p.restore();
            } else {
                if(queue && queue->needsRecovery(item.id,key))missingVisible=true;
                p.setPen(muted); p.setFont(placeholderFont);
                p.drawText(imageArea,Qt::AlignCenter,kindPlaceholder(item.kind));
                if(loading.contains(item.id)) {
                    p.setPen(spinnerPen); p.setBrush(Qt::NoBrush);
                    p.drawArc(QRectF(imageArea.right()-20,imageArea.bottom()-20,14,14),-int(elapsed%960)*360*16/960,250*16);
                }
            }
            p.setBrush(Qt::NoBrush); p.setPen(QPen(edge,1));
            p.drawRoundedRect(QRectF(imageArea).adjusted(.5,.5,-.5,-.5),radius,radius);
            if(active || hot || marked) {
                p.setPen(QPen(active || marked?accent:muted,active || marked?2:1));
                p.drawRoundedRect(frame,radius+2,radius+2);
            }
            if(projectCards) {
                auto label=r.adjusted(4,r.height()-FilmCaptionHeight,-23,0);
                if(!item.viewed) {
                    p.setPen(Qt::NoPen); p.setBrush(unseen);
                    p.drawEllipse(QPoint(label.left()+3,label.center().y()),3,3);
                    label.adjust(12,0,0,0);
                }
                p.setFont(titleFont); p.setPen(active?accent:muted);
                p.drawText(label,Qt::AlignVCenter,QString::number(item.bundleSize)+(item.bundleSize==1?" preview":" previews"));
                Chrome::icon(Chrome::Symbol::Forward).paint(&p,r.right()-18,label.center().y()-8,16,16);
                continue;
            }
            const bool showCheck=!selectionOnly && !item.bundleSize && (hot || marked || !checked.isEmpty() || (active && hasFocus()));
            const int end=showCheck?33:item.bundleSize?23:4;
            auto title=compact?r.adjusted(4,r.height()-FilmCaptionHeight+1,-end,-1):r.adjusted(4,r.height()-CaptionHeight+5,-end,-20);
            if(!selectionOnly && !item.viewed && compact) {
                p.setPen(Qt::NoPen); p.setBrush(unseen); p.drawEllipse(QPoint(title.left()+3,title.center().y()),3,3);
                title.adjust(12,0,0,0);
            }
            p.setFont(titleFont); p.setPen(active?accent:text);
            if(tileTextCache.size()>512 && !tileTextCache.contains(i))tileTextCache.clear();
            auto& cachedText=tileTextCache[i];
            if(cachedText.titleWidth!=title.width()) {
                cachedText.titleWidth=title.width();
                cachedText.title=titleFm.elidedText(item.label,Qt::ElideMiddle,title.width());
            }
            p.drawText(title,Qt::AlignLeft|Qt::AlignVCenter,cachedText.title);
            auto subtitle=r.adjusted(4,r.height()-20,-end,-1);
            if(!selectionOnly && !item.viewed && !compact) {
                p.setPen(Qt::NoPen); p.setBrush(unseen);
                p.drawEllipse(QPoint(subtitle.left()+3,subtitle.center().y()),3,3);
                subtitle.adjust(12,0,0,0);
            }
            p.setPen(muted); p.setFont(subtitleFont);
            if(cachedText.subtitleWidth!=subtitle.width()) {
                cachedText.subtitleWidth=subtitle.width();
                const auto kind=kindPlaceholder(item.kind);
                const QString rawSub=item.bundleSize==1?QStringLiteral("1 preview"):item.bundleSize?QString("%1 previews").arg(item.bundleSize)
                    :(compact || grouped || item.projectLabel.isEmpty()?kind:kind+QStringLiteral("  ·  ")+item.projectLabel);
                cachedText.subtitle=subtitleFm.elidedText(rawSub,Qt::ElideRight,subtitle.width());
            }
            if(!compact)p.drawText(subtitle,Qt::AlignLeft|Qt::AlignVCenter,cachedText.subtitle);
            if(item.bundleSize) {
                Chrome::icon(Chrome::Symbol::Forward).paint(&p,QRect(r.right()-18,r.bottom()-30,16,16));
            }
            if(!showCheck)continue;
            const auto box=checkbox(i);
            Chrome::check(p,QRectF(box).adjusted(6,6,-6,-6),checked.contains(item.id),
                          hover==i && box.contains(hoverPosition),accent,pal.color(QPalette::HighlightedText),
                          muted,wellColor);
        }
    }
    if(missingVisible && !recoveryScheduled) {
        recoveryScheduled=true;
        QTimer::singleShot(0,this,[this] {
            recoveryScheduled=false;
            if(isVisible() && queue)queue->recoverVisible();
        });
    }
}
void OverviewGrid::warmItems(const QList<preview::LibrarySource>& all,QStringList next,QSet<QString> shown,bool ready,bool enabled,QStringList models) {
    const bool changed=!hasWarmItems || all!=warmSources || models!=inlineModels;
    hasWarmItems=true; nearby=std::move(next); active=std::move(shown); warmReady=ready; warmEnabled=enabled;
    if(changed) {
        warmSources=all;
        inlineModels=std::move(models);
        QList<ThumbnailQueue::Item> targets; targets.reserve(all.size()+inlineModels.size());
        for(const auto& item:all)targets.append({item.id,item.path,item.kind});
        for(const auto& path:std::as_const(inlineModels))targets.append({path,path,"model",true});
        if(queue)queue->setItems(targets);
    }
    syncDemand();
}
QStringList OverviewGrid::workingIds() const { return queue?queue->workingIds():QStringList{}; }
bool OverviewGrid::backgroundAllowed() const { return queue && queue->backgroundAllowed(); }
void OverviewGrid::selectionDemand(QStringList ids,bool open) {
    selectionIds=std::move(ids);selectionOpen=open;syncDemand();
}
void OverviewGrid::syncDemand() {
    if(!queue) {
        if(isVisible()) {
            const auto viewRect=viewport()->rect();
            const auto [first,end]=visibleTileRange(viewRect);
            for(int i=first;i<end;++i)if(tile(i).intersects(viewRect)) {
                const auto& id=items[i].id;
                keys[id]=keyFor?keyFor(id):QString();
            }
        }
        pruneKeys(true); return;
    }
    const bool enabled=window()->isVisible() && !window()->isMinimized();
    QStringList visible;
    QStringList next=nearby;
    if(isVisible()) {
        const auto viewRect=viewport()->rect();
        const auto [first,end]=visibleTileRange(viewRect);
        if(!selectionOpen && !queue->warmsAllItems() && first<end) {
            // Use displayed order so grouped, filtered and compact layouts prefetch
            // the tiles the user can actually scroll to.
            for(int i=end;i<std::min<int>(items.size(),end+columns());++i)next.append(items[i].id);
            for(int i=first-1;i>=std::max(0,first-columns());--i)next.append(items[i].id);
        }
        visible.reserve(end-first);
        bool addedProtected=false;
        for(int i=first;i<end;++i) {
            if(!tile(i).intersects(viewRect))continue;
            const auto& id=items[i].id;
            visible.append(id);
            // Reparenting clears the viewport keys. Active Gallery images already have
            // a cached thumbnail and are deliberately excluded from queue callbacks.
            if(compact && keyFor && active.contains(id) && !keys.contains(id)) {
                keys.insert(id,keyFor(id));
                addedProtected=true;
                viewport()->update(paintArea(i));
            }
        }
        if(addedProtected)syncProtectedThumbnails();
    }
    auto excluded=active;
    if(selectionOpen)for(const auto& id:selectionIds)excluded.remove(id);
    QStringList foreground;
    if(selectionOpen)foreground=selectionIds;
    else if(inlineModels.isEmpty())foreground=std::move(visible);
    else {
        foreground.reserve(inlineModels.size()+visible.size());
        foreground.append(inlineModels);
        foreground.append(visible);
    }
    thumbnailStateNotified=false;
    queue->demand(std::move(foreground),selectionOpen?QStringList{}:std::move(next),std::move(excluded),
        enabled && (selectionOpen || isVisible() || (hasWarmItems && warmEnabled)),!selectionOpen && hasWarmItems && warmReady && warmEnabled,
        !selectionOpen && isVisible() && !tiles.isEmpty() && tiles.front().width()*devicePixelRatioF()>preview::PreviewCache::ThumbnailWidth);
    if(!thumbnailStateNotified)thumbnailState();
}
void OverviewGrid::thumbnailState() {
    thumbnailStateNotified=true;
    const auto previous=loading;
    loading=queue->loadingIds();
    bool animate=false;
    if(isVisible() && !loading.isEmpty()) {
        const auto viewRect=viewport()->rect();
        const auto [first,end]=visibleTileRange(viewRect);
        for(const auto& id:loading) {
            const int i=itemIndex.value(id,-1);
            if(i>=first && i<end && tile(i).intersects(viewRect)) { animate=true; break; }
        }
    }
    if(animate && !spinner.isActive()) { spinClock.start(); spinner.start(); }
    else if(!animate && spinner.isActive())spinner.stop();
    if(previous!=loading) {
        for(const auto& id:previous)if(!loading.contains(id))updateTile(id);
        for(const auto& id:loading)if(!previous.contains(id))updateTile(id);
    }
}
void OverviewGrid::invalidate() { keys.clear(); syncProtectedThumbnails(); if(queue)queue->refresh(true); viewport()->update(); syncDemand(); }
void OverviewGrid::refresh() {
    if(isVisible()) {
        const auto viewRect=viewport()->rect();
        const auto [first,end]=visibleTileRange(viewRect);
        for(int i=first;i<end;++i)if(tile(i).intersects(viewRect)) {
            const auto& id=items[i].id;
            keys[id]=keyFor?keyFor(id):QString();
        }
    }
    pruneKeys(true); if(queue)queue->refresh(); viewport()->update(); syncDemand();
}
void OverviewGrid::resizeEvent(QResizeEvent* e) {
    QAbstractScrollArea::resizeEvent(e);
    if(reflowing)return;
    reflow(scrollAnchor()); syncDemand(); if(viewportChanged)viewportChanged();
}
void OverviewGrid::showEvent(QShowEvent* e) { QAbstractScrollArea::showEvent(e); reflow(scrollAnchor()); syncDemand(); if(selectionOnly && viewportChanged)viewportChanged(); }
void OverviewGrid::hideEvent(QHideEvent* e) { keys.clear(); syncProtectedThumbnails(); invalidateTextCache(); hover=-1; hoverPosition={-1,-1}; viewport()->unsetCursor(); spinner.stop(); QAbstractScrollArea::hideEvent(e); syncDemand(); }
void OverviewGrid::changeEvent(QEvent* e) {
    QAbstractScrollArea::changeEvent(e);
    if(e->type()==QEvent::FontChange || e->type()==QEvent::StyleChange || e->type()==QEvent::ApplicationFontChange) {
        for(auto& slot:headingButtonPool)slot.galleryWidth=-1;
        invalidateTextCache();
        if(!headings.isEmpty() && !reflowing)syncHeadingButtons();
    }
}
void OverviewGrid::scrollContentsBy(int,int) {
    if(reflowing)return;
    // Repaint from the logical scroll origin instead of shifting rounded device
    // pixels, which can drift relative to later partial paints at fractional DPR.
    syncHeadingButtons(); viewport()->update();
}
void OverviewGrid::mousePressEvent(QMouseEvent* e) {
    if (e->button()!=Qt::LeftButton) return;
    setFocus(Qt::MouseFocusReason);
    const auto pos=e->position().toPoint();
    const int i=tileAt(pos);
    if(i<0 || i>=items.size())return;
    const auto id=items[i].id;
    if(items[i].bundleSize) {
        const auto project=items[i].project;
        QTimer::singleShot(0,this,[this,project] { if(galleryRequested)galleryRequested(project); });
        return;
    }
    if (!selectionOnly && (checkbox(i).contains(pos) || (e->modifiers() & (Qt::ControlModifier|Qt::ShiftModifier)))) {
        if (marked) marked(id,e->modifiers());
        return;
    }
    // Defer navigation until the event receiver has finished dispatching.
    QTimer::singleShot(0,this,[this,id] { if (activated) activated(id); });
}
void OverviewGrid::mouseMoveEvent(QMouseEvent* e) {
    updateHover(e->position().toPoint());
}
void OverviewGrid::updateHover(QPoint position) {
    const bool validHover=hover>=0 && hover<items.size() && hover<tiles.size();
    const bool hadCheckbox=validHover && !selectionOnly && !items[hover].bundleSize;
    const bool wasOverCheckbox=hadCheckbox && checkbox(hover).contains(hoverPosition);
    hoverPosition=position;
    const auto viewRect=viewport()->rect();
    const int next=viewRect.contains(position)?tileAt(position):-1;
    if(hover!=next) {
        const auto previous=hover;
        hover=next;
        if(hover>=0)viewport()->setCursor(Qt::PointingHandCursor);
        else viewport()->unsetCursor();
        if(previous>=0 && previous<tiles.size()) {
            const auto area=paintArea(previous);
            if(area.intersects(viewRect))viewport()->update(area);
        }
        if(hover>=0 && hover<tiles.size()) {
            const auto area=paintArea(hover);
            if(area.intersects(viewRect))viewport()->update(area);
        }
    } else if(hover>=0 && hover<items.size() && !selectionOnly && !items[hover].bundleSize && wasOverCheckbox!=checkbox(hover).contains(position)) {
        const auto area=paintArea(hover);
        if(area.intersects(viewRect))viewport()->update(area);
    }
}
void OverviewGrid::contextMenuEvent(QContextMenuEvent* event) {
    if(fileMenuRequested || organizeRequested) {
        const bool keyboard=event->reason()==QContextMenuEvent::Keyboard;
        const int i=keyboard?itemIndex.value(current,-1):tileAt(event->pos());
        if(i>=0 && i<items.size() && i<tiles.size()) {
            const auto rect=tile(i);
            const auto position=keyboard?viewport()->mapToGlobal(rect.center()):event->globalPos();
            if(items[i].bundleSize) {
                if(organizeRequested)organizeRequested(items[i].project,position);
                event->accept(); return;
            }
            if(fileMenuRequested) {
                fileMenuRequested(items[i].id,position);
                event->accept(); return;
            }
        }
    }
    const int h=headingAt(event->pos());
    if(h>=0 && h<headings.size()) {
        const auto& heading=headings[h];
        if(organizeRequested && !heading.id.isEmpty())organizeRequested(heading.id,event->globalPos());
        event->accept(); return;
    }
    QAbstractScrollArea::contextMenuEvent(event);
}
bool OverviewGrid::viewportEvent(QEvent* event) {
    if (event->type()==QEvent::ToolTip) {
        if (hover>=0 && hover<items.size()) {
            const auto& item=items[hover];
            if(item.bundleSize) {
                QToolTip::showText(QCursor::pos(),item.label+QString("\nOpen %1 previews in Gallery").arg(item.bundleSize),viewport());
                return true;
            }
            const QString status=selectionOnly?QString():item.viewed?"\nSeen":"\nNew";
            QToolTip::showText(QCursor::pos(),item.label+"\n"+item.path+status+
                (selectionOnly?"\nClick to compare":"\nClick to open · Checkbox / Ctrl+click to select · Shift+click for a range"),viewport());
        }
        return true;
    }
    if (event->type()==QEvent::Leave)updateHover({-1,-1});
    return QAbstractScrollArea::viewportEvent(event);
}
void OverviewGrid::moveSelection(int delta) {
    if (items.isEmpty()) return;
    const int at=itemIndex.value(current,0);
    const auto id=items[std::clamp(at+delta,0,int(items.size()-1))].id;
    select(id,true);
    if (selected) selected(id);
}
void OverviewGrid::keyPressEvent(QKeyEvent* e) {
    const bool open=e->key()==Qt::Key_Return || e->key()==Qt::Key_Enter || e->key()==Qt::Key_Space;
    if(open) {
        const int idx=itemIndex.value(current,-1);
        if(idx>=0 && idx<items.size() && items[idx].bundleSize) {
            const auto project=items[idx].project;
            if(galleryRequested && !(e->modifiers() & Qt::ControlModifier))galleryRequested(project);
            return;
        }
    }
    if (!selectionOnly && e->key()==Qt::Key_Space && (e->modifiers() & Qt::ControlModifier)) {
        if (!current.isEmpty() && marked) marked(current,e->modifiers());
        return;
    }
    if (open) { if (!current.isEmpty() && activated) activated(current); return; }
    switch(e->key()) {
        case Qt::Key_Left: moveSelection(-1); break;
        case Qt::Key_Right: moveSelection(1); break;
        case Qt::Key_Up: moveSelection(-columns()); break;
        case Qt::Key_Down: moveSelection(columns()); break;
        case Qt::Key_Home: moveSelection(-itemCount()); break;
        case Qt::Key_End: moveSelection(itemCount()); break;
        default: QAbstractScrollArea::keyPressEvent(e);
    }
}
QJsonObject OverviewGrid::describe(QWidget* window) const {
    QJsonArray visible;
    const auto viewRect=viewport()->rect();
    const auto [first,end]=visibleTileRange(viewRect);
    for (int i=first;i<end;++i) {
        const auto r=tile(i);
        if (!r.intersects(viewRect))continue;
        const auto origin=viewport()->mapTo(window,r.topLeft());
        const auto box=checkbox(i); const auto boxOrigin=viewport()->mapTo(window,box.topLeft());
        visible.append(QJsonObject{{"id",items[i].id},{"project",items[i].project},{"x",origin.x()},{"y",origin.y()},{"width",r.width()},{"height",r.height()},
            {"viewed",items[i].viewed},{"bundle_size",items[i].bundleSize},{"label",items[i].label},
            {"thumbnail_ready",!cache->peekThumbnail(keys.value(items[i].id)).isNull()},
            {"detailed",!cache->peekDetail(keys.value(items[i].id)).isNull()},
            {"checked",!items[i].bundleSize && checked.contains(items[i].id)},
            {"checkbox",items[i].bundleSize?QJsonObject{}:QJsonObject{{"x",boxOrigin.x()},{"y",boxOrigin.y()},{"width",box.width()},{"height",box.height()}}}});
    }
    QJsonArray groups;
    for(const auto& heading:headings) {
        QJsonObject group{{"id",heading.id},{"label",heading.label},{"nested",heading.nested}};
        if(heading.buttonSlot>=0) {
            const auto& slot=headingButtonPool[heading.buttonSlot];
            for(const auto& action:{std::pair{"gallery_button",slot.gallery},std::pair{"close_button",slot.close}}) {
                if(const auto* button=action.second;button && button->isVisible()) {
                    const auto origin=button->mapTo(window,QPoint());
                    group[action.first]=QJsonObject{{"x",origin.x()},{"y",origin.y()},{"width",button->width()},{"height",button->height()}};
                }
            }
        }
        groups.append(group);
    }
    auto result=queue?queue->metrics():QJsonObject{};
    result["visible"]=isVisible(); result["compact"]=compact; result["grouped"]=grouped; result["groups"]=groups;
    result["native"]=bool(internalWinId());
    int nativeAncestors=0;
    for(auto* parent=parentWidget();parent && !parent->isWindow();parent=parent->parentWidget())
        if(parent->internalWinId())++nativeAncestors;
    result["native_ancestors"]=nativeAncestors;
    result["items"]=items.size(); result["columns"]=columns(); result["tiles"]=visible;
    result["highlighted"]=current;
    const auto origin=viewport()->mapTo(window,QPoint());
    result["viewport"]=QJsonObject{{"x",origin.x()},{"y",origin.y()},{"width",viewport()->width()},{"height",viewport()->height()}};
    if(emptyAction->isVisible()) {
        const auto at=emptyAction->mapTo(window,QPoint());
        result["empty_action"]=QJsonObject{{"text",emptyAction->text()},{"x",at.x()},{"y",at.y()},
            {"width",emptyAction->width()},{"height",emptyAction->height()}};
    }
    result["scroll"]=verticalScrollBar()->value(); result["scroll_max"]=verticalScrollBar()->maximum();
    result["loading_id"]=loading.isEmpty()?QString():*loading.begin(); result["spinner_active"]=spinner.isActive();
    return result;
}
