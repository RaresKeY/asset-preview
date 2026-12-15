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
#include <tuple>

namespace { constexpr int Gap=5,TileWidth=162,TileHeight=130,HeadingInset=2,HeadingIconSize=20,HeadingActionGap=8; }
OverviewGrid::OverviewGrid(preview::PreviewCache* store,const QString& jobDirectory,QWidget* parent,bool choose):QAbstractScrollArea(parent),cache(store),selectionOnly(choose),queue(choose?nullptr:new ThumbnailQueue(store,jobDirectory,this)) {
    setObjectName("overviewGrid"); setFrameShape(QFrame::NoFrame);
    verticalScrollBar()->setStyleSheet(R"(
        QScrollBar:vertical { width:10px; background:transparent; margin:4px 1px; }
        QScrollBar::handle:vertical { background:palette(mid); min-height:28px; border-radius:4px; }
        QScrollBar::handle:vertical:hover { background:palette(link); }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:transparent; }
    )");
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::StrongFocus); setAccessibleName("All open previews");
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent); viewport()->setMouseTracking(true);
    if(queue) {
        queue->keyFor=[this](const QString& id) { return keyFor?keyFor(id):QString(); };
        queue->configFor=[this](const QString& id) { return configFor?configFor(id):QJsonObject{}; };
        queue->changed=[this](const QString& id,const QString& key) {
            if(thumbnailChanged)thumbnailChanged(id);
            if(!isVisible())return;
            for(int i=0;i<items.size();++i)if(items[i].id==id) {
                const auto r=tile(i);
                if(r.intersects(viewport()->rect())) { keys[id]=key; syncProtectedThumbnails(); updateTile(id); }
                break;
            }
        };
        queue->activityChanged=[this] { thumbnailState(); };
        queue->sourcesChanged=[this] { if(viewportChanged)viewportChanged(); };
    }
    spinner.setTimerType(Qt::PreciseTimer); spinner.setInterval(16);
    connect(&spinner,&QTimer::timeout,this,[this] {
        for(int i=0;i<items.size();++i)if(loading.contains(items[i].id)) {
            const auto damage=spinnerRect(i).toAlignedRect().adjusted(-2,-2,2,2);
            if(damage.intersects(viewport()->rect()))viewport()->update(damage);
        }
    });
    connect(verticalScrollBar(),&QScrollBar::valueChanged,this,[this] {
        if(reflowing)return;
        updateHover(hoverPosition); pruneKeys(); viewport()->update(); syncDemand(); if(viewportChanged)viewportChanged();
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
    const auto imageArea=tile(i).adjusted(3,3,-3,-36);
    return QRectF(imageArea.right()-20,imageArea.bottom()-20,14,14);
}
QRect OverviewGrid::checkbox(int i) const {
    const auto r=tile(i);
    return {r.right()-33,r.top()+6,28,28};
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
        for (const auto& match:matches) next.append(allItems[match.index]);
    }
    if (unviewedOnly) next.removeIf([](const Item& item) { return item.viewed; });
    const bool changed=grouped!=groups || bundled!=collapse || items!=next;
    bundled=collapse;
    grouped=groups;
    if (changed) {
        QSet<QString> surviving;
        for(const auto& item:next)surviving.insert(item.id);
        const auto anchor=scrollAnchor(surviving);
        QHash<QString,int> previousIndex; previousIndex.reserve(items.size());
        for (int i=0;i<items.size();++i) previousIndex.insert(items[i].id,i);
        QMap<QString,QString> retained;
        for (const auto& item:next) {
            const auto it=previousIndex.constFind(item.id);
            if (it!=previousIndex.cend()) {
                const auto& previous=items[*it];
                if (item.path==previous.path && item.kind==previous.kind && keys.contains(item.id))
                    retained.insert(item.id,keys.value(item.id));
            }
        }
        items=std::move(next); keys=std::move(retained); reflow(anchor);
    }
    if (std::none_of(items.begin(),items.end(),[&](const auto& item) { return item.id==target; })) target=items.isEmpty()?QString():items.first().id;
    if(queue && !hasWarmItems) {
        QList<ThumbnailQueue::Item> targets;
        for(const auto& item:items)targets.append({item.id,item.path,item.kind});
        queue->setItems(targets);
    }
    select(target); syncDemand();
}
void OverviewGrid::select(const QString& id,bool reveal) {
    const auto previous=current;
    if (id.isEmpty() || std::any_of(items.begin(),items.end(),[&](const auto& item) { return item.id==id; })) current=id;
    if (reveal) for (int i=0;i<items.size();++i) if (items[i].id==id) {
        const auto r=tile(i);
        if (r.top()<0) verticalScrollBar()->setValue(verticalScrollBar()->value()+r.top()-Gap);
        else if (r.bottom()>viewport()->height()) verticalScrollBar()->setValue(verticalScrollBar()->value()+r.bottom()-viewport()->height()+Gap);
        break;
    }
    if(previous!=current) { updateTile(previous); updateTile(current); }
}
void OverviewGrid::updateTile(const QString& id) {
    for(int i=0;i<items.size();++i)if(items[i].id==id) { viewport()->update(paintArea(i)); break; }
}
OverviewGrid::ScrollAnchor OverviewGrid::scrollAnchor(const QSet<QString>& surviving) const {
    for(int i=0;i<items.size() && i<tiles.size();++i)
        if((surviving.isEmpty() || surviving.contains(items[i].id)) && tile(i).intersects(viewport()->rect()))
            return {items[i].id,tile(i).top()};
    return {};
}
void OverviewGrid::setCompact(bool value) {
    if(compact==value)return;
    const auto anchor=scrollAnchor(); compact=value;
    setAccessibleName(value?"Gallery thumbnails":"All open previews");
    reflow(anchor); syncDemand();
}
void OverviewGrid::reflow(const ScrollAnchor& anchor) {
    const int Gap=compact ? 4 : ::Gap;
    const int TileWidth=compact ? 110 : ::TileWidth,TileHeight=compact ? 106 : ::TileHeight;
    if(reflowing)return;
    const QScopedValueRollback guard(reflowing,true);
    QSize extent;
    do {
        extent=viewport()->size();
        const int cols=std::max(1,(extent.width()-Gap)/(TileWidth+Gap));
        const int available=std::max(cols,extent.width()-Gap*(cols+1));
        QList<QRect> nextTiles; QList<Heading> nextHeadings;
        nextTiles.reserve(items.size());
        int y=Gap,col=0; QString previous,previousRoot; bool first=true;
        for(const auto& item:items) {
            const bool nestedBundle=bundled && !item.parent.isEmpty();
            const auto section=nestedBundle?item.parent:item.project;
            if(grouped && (first || section!=previous)) {
                if(col) { y+=TileHeight+Gap; col=0; }
                const auto root=item.parent.isEmpty()?item.project:item.parent;
                if(!nestedBundle && !item.parent.isEmpty() && (first || root!=previousRoot)) {
                    nextHeadings.append({root,item.parentLabel,QRect(Gap,y,std::max(1,extent.width()-2*Gap),24)}); y+=26;
                }
                const int indent=section==root?0:18;
                nextHeadings.append({section,nestedBundle?item.parentLabel:item.projectLabel,QRect(Gap+indent,y,std::max(1,extent.width()-2*Gap-indent),24),indent!=0}); y+=26;
                previousRoot=root;
            }
            // Divide edges, so rounding remainder is distributed across columns.
            const int left=Gap+col*Gap+col*available/cols;
            const int right=Gap+col*Gap+(col+1)*available/cols;
            nextTiles.append(QRect(left,y,right-left,TileHeight));
            if(++col==cols) { col=0; y+=TileHeight+Gap; }
            previous=section; first=false;
        }
        if(col)y+=TileHeight+Gap;
        tiles=std::move(nextTiles); headings=std::move(nextHeadings); layoutColumns=cols;
        verticalScrollBar()->setPageStep(extent.height());
        verticalScrollBar()->setSingleStep(std::max(16,fontMetrics().height()+Gap));
        verticalScrollBar()->setRange(0,std::max(0,y-extent.height()));
        // Showing/hiding the vertical bar can synchronously resize the viewport.
        // Commit one consistent geometry before publishing demand or painting.
    } while(extent!=viewport()->size());
    if(!anchor.id.isEmpty())for(int i=0;i<items.size();++i)if(items[i].id==anchor.id) {
        verticalScrollBar()->setValue(tiles[i].top()-anchor.top); break;
    }
    updateHover(hoverPosition);
    syncHeadingButtons();
    pruneKeys();
    // Reflow can move every tile/header, including inside an existing viewport.
    viewport()->update();
}
void OverviewGrid::syncHeadingButtons() {
    QSet<QString> retained;
    for(const auto& heading:headings) {
        retained.insert(heading.id);
        auto& buttons=headingButtons[heading.id];
        auto*& button=buttons.gallery;
        if(!button) {
            button=new QToolButton(viewport());
            button->setObjectName("overviewGalleryButton");
            button->setText("View in Gallery");
            button->setFocusPolicy(Qt::StrongFocus);
            connect(button,&QToolButton::clicked,this,[this,id=heading.id] {
                // Layout navigation may reparent this viewport and remove headers.
                QTimer::singleShot(0,this,[this,id] { if(galleryRequested)galleryRequested(id); });
            });
            buttons.close=new QToolButton(viewport());
            buttons.close->setObjectName("overviewCloseGroupButton");
            const auto actions=QStringLiteral(R"(
                QToolButton { color:#f5f7fa; background:#212830; border:1px solid #48505a;
                              border-radius:4px; padding:0 5px; }
                QToolButton#overviewCloseGroupButton { padding:0; }
                QToolButton:hover, QToolButton:focus { color:#10191c; background:#62e7d5; }
                QToolButton#overviewCloseGroupButton:hover { background:#ffaaa5; color:#301614; }
            )");
            button->setStyleSheet(actions);
            buttons.close->setStyleSheet(actions);
            buttons.close->setAutoRaise(true);
            buttons.close->setText("×");
            buttons.close->setFocusPolicy(Qt::StrongFocus);
            connect(buttons.close,&QToolButton::clicked,this,[this,id=heading.id] {
                QTimer::singleShot(0,this,[this,id] { if(closeGroupRequested)closeGroupRequested(id); });
            });
        }
        button->setAccessibleName("View "+heading.label+" in Gallery");
        button->setToolTip("View "+heading.label+" in Gallery");
        buttons.close->setAccessibleName("Close "+heading.label);
        buttons.close->setToolTip("Close all previews in "+heading.label+"; keep files");
        const auto r=heading.rect.translated(0,-verticalScrollBar()->value());
        const int width=std::max(1,std::min(button->sizeHint().width(),r.width()-HeadingIconSize-HeadingActionGap));
        buttons.close->setGeometry(r.right()-HeadingIconSize+1,r.top()+HeadingInset,HeadingIconSize,HeadingIconSize);
        button->setGeometry(buttons.close->x()-HeadingActionGap-width,r.top()+HeadingInset,width,HeadingIconSize);
        button->setVisible(!compact && r.intersects(viewport()->rect()));
        buttons.close->setVisible(!compact && r.intersects(viewport()->rect()));
    }
    for(auto it=headingButtons.begin();it!=headingButtons.end();) {
        if(!retained.contains(it.key())) {
            for(auto* button:{it->gallery,it->close}) { button->hide(); button->deleteLater(); }
            it=headingButtons.erase(it);
        }
        else ++it;
    }
}
QStringList OverviewGrid::visibleIds() const {
    QStringList ids;
    for (int i=0;i<items.size();++i) if (tile(i).intersects(viewport()->rect())) ids.append(items[i].id);
    return ids;
}
void OverviewGrid::pruneKeys() {
    // Sources are watched only while visible; validate them anew on return.
    const auto visibleList=visibleIds();
    const QSet<QString> visible(visibleList.begin(),visibleList.end());
    for (auto it=keys.begin();it!=keys.end();) {
        if (!visible.contains(it.key())) it=keys.erase(it); else ++it;
    }
    syncProtectedThumbnails();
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
    const bool dark=pal.color(QPalette::Window).lightness()<128;
    const auto accent=pal.color(QPalette::Highlight);
    const auto text=pal.color(QPalette::WindowText);
    const auto muted=pal.color(QPalette::PlaceholderText);
    p.fillRect(viewport()->rect(),pal.color(QPalette::Base));
    QLinearGradient sheen(0,0,viewport()->width(),viewport()->height());
    auto tint=Theme::mint(dark);
    tint.setAlpha(dark?15:10);
    sheen.setColorAt(0,tint);
    tint.setAlpha(0);
    sheen.setColorAt(.65,tint);
    p.fillRect(viewport()->rect(),sheen);
    if (items.isEmpty()) {
        QString message="No open previews\nOpen or drop assets to build your overview.";
        if (selectionOnly || searching()) message="No matching previews";
        else if (unviewedOnly) message="No new previews";
        else if (incomingOnly) message="No incoming previews";
        p.setPen(pal.color(QPalette::PlaceholderText));
        p.drawText(viewport()->rect(),Qt::AlignCenter,message);
        return;
    }
    for (const auto& heading:headings) {
        const auto r=heading.rect.translated(0,-verticalScrollBar()->value()); if (!event->region().intersects(r)) continue;
        projectIcon(heading.id).paint(&p,QRect(r.left(),r.top()+HeadingInset,HeadingIconSize,HeadingIconSize));
        const auto* button=headingButtons.value(heading.id).gallery;
        const int reserve=!compact && button?r.right()-button->x()+1+HeadingActionGap:0;
        p.save();
        auto headingFont=p.font();
        headingFont.setWeight(QFont::DemiBold);
        if(!compact && !heading.nested && headingFont.pointSizeF()>0)headingFont.setPointSizeF(headingFont.pointSizeF()+1.5);
        p.setFont(headingFont);
        p.setPen(text); p.drawText(r.adjusted(27,0,-reserve,0),Qt::AlignVCenter,p.fontMetrics().elidedText(heading.label,Qt::ElideRight,std::max(0,r.width()-30-reserve)));
        p.restore();
    }
    bool missingVisible=false;
    for (int i=0;i<items.size();++i) {
        const auto r=tile(i); if (!event->region().intersects(paintArea(i))) continue;
        const auto& item=items[i]; const bool active=item.id==current;
        const QRectF frame=QRectF(r).adjusted(1,1,-1,-1);
        QLinearGradient glass(frame.topLeft(),frame.bottomLeft());
        glass.setColorAt(0,dark?QColor(255,255,255,21):QColor(255,255,255,235));
        glass.setColorAt(1,dark?QColor(255,255,255,9):QColor(255,255,255,145));
        const auto edge=dark?QColor(224,243,255,40):QColor(55,84,108,58);
        p.setBrush(glass);
        p.setPen(QPen(active || hover==i?accent:edge,active?2:1));
        p.drawRoundedRect(frame,7,7);
        const auto imageArea=r.adjusted(3,3,-3,-36);
        QPainterPath well;
        well.addRoundedRect(imageArea,5,5);
        p.save();
        p.setClipPath(well,Qt::IntersectClip);
        p.fillPath(well,dark?QColor(4,8,14,135):QColor(125,155,165,28));
        const auto key=keys.value(item.id);
        const auto image=cache->peekThumbnail(key);
        if (!image.isNull()) {
            const auto size=image.size().scaled(imageArea.size(),Qt::KeepAspectRatio);
            const bool enlargePixels=item.kind=="image" && size.width()>=image.width() && size.height()>=image.height();
            p.setRenderHint(QPainter::SmoothPixmapTransform,!enlargePixels);
            p.drawImage(QRect(imageArea.center()-QPoint(size.width()/2,size.height()/2),size),image);
        } else {
            if(queue && queue->needsRecovery(item.id,key))missingVisible=true;
            p.setPen(pal.color(QPalette::PlaceholderText)); auto font=p.font(); font.setBold(true); p.setFont(font);
            p.drawText(imageArea,Qt::AlignCenter,item.kind=="image"?"Image":item.kind=="model"?"3D":item.kind=="material"?"Material":item.kind=="audio"?"Audio":item.kind=="video"?"Video":item.kind=="file"?"File":item.kind=="selection"?"Selection":"Graph");
            if(loading.contains(item.id)) {
                p.setPen(QPen(pal.color(QPalette::Highlight),2,Qt::SolidLine,Qt::RoundCap));
                const auto elapsed=spinClock.isValid()?spinClock.elapsed():0;
                p.drawArc(spinnerRect(i),-int(elapsed%960)*360*16/960,250*16);
            }
        }
        p.restore();
        auto font=p.font(); font.setWeight(QFont::DemiBold); p.setFont(font); p.setPen(text);
        auto title=r.adjusted(6,r.height()-35,-6,-16);
        if (!selectionOnly && !item.viewed) {
            const QPoint center(title.right()-5,title.center().y());
            p.save();
            p.setPen(Qt::NoPen);
            p.setBrush(accent);
            p.drawPolygon(QPolygon{center+QPoint(0,-5),center+QPoint(5,0),center+QPoint(0,5),center+QPoint(-5,0)});
            p.restore();
            title.adjust(0,0,-16,0);
        }
        p.drawText(title,Qt::AlignLeft|Qt::AlignVCenter,p.fontMetrics().elidedText(item.label,Qt::ElideMiddle,title.width()));
        p.setPen(muted); font.setWeight(QFont::Normal); font.setPointSizeF(std::max(8.0,font.pointSizeF()-1)); p.setFont(font);
        p.drawText(r.adjusted(6,r.height()-18,item.bundleSize?-20:-6,-2),Qt::AlignLeft|Qt::AlignVCenter,p.fontMetrics().elidedText(item.bundleSize?QString("%1 previews").arg(item.bundleSize):(compact?item.kind.toUpper():item.projectLabel+" · "+item.kind.toUpper()),Qt::ElideRight,r.width()-(item.bundleSize?26:12)));
        p.setFont(viewport()->font());
        if(item.bundleSize) {
            p.save();
            const QRect badge(r.left()+6,r.top()+6,26,22);
            p.setPen(QColor(220,242,250,70)); p.setBrush(QColor(13,23,29,220));
            p.drawRoundedRect(badge,4,4);
            p.setPen(QPen(Theme::mint(true),1.4,Qt::SolidLine,Qt::RoundCap)); p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(badge.adjusted(6,8,-6,-4),2,2);
            p.drawLine(badge.left()+8,badge.top()+5,badge.right()-8,badge.top()+5);
            const auto tip=r.bottomRight()-QPoint(11,11);
            p.setPen(QPen(accent,1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygon{tip-QPoint(4,4),tip,tip+QPoint(-4,4)});
            p.restore();
            continue;
        }
        if(selectionOnly)continue;
        const auto box=checkbox(i);
        const bool marked=checked.contains(item.id);
        const bool pointing=hover==i && box.contains(hoverPosition);
        p.save();
        p.setBrush(marked?Theme::mint(true):QColor(13,23,29,200));
        p.setPen(QPen(pointing || marked?Theme::mint(true):QColor("#b7c8d3"),1.4));
        p.drawRoundedRect(box.adjusted(5,5,-5,-5),5,5);
        if(marked) {
            const QPoint center=box.center();
            p.setPen(QPen(QColor("#10191c"),2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygon{center-QPoint(4,0),center+QPoint(-1,3),center+QPoint(5,-3)});
        }
        p.restore();
    }
    if(missingVisible && !recoveryScheduled) {
        recoveryScheduled=true;
        QTimer::singleShot(0,this,[this] {
            recoveryScheduled=false;
            if(isVisible() && queue)queue->recoverVisible();
        });
    }
}
void OverviewGrid::warmItems(QList<Item> all,QStringList next,QSet<QString> shown,bool ready,bool enabled,QStringList models) {
    inlineModels=std::move(models);
    hasWarmItems=true; nearby=std::move(next); active=std::move(shown); warmReady=ready; warmEnabled=enabled;
    QList<ThumbnailQueue::Item> targets; targets.reserve(all.size());
    for(const auto& item:all)targets.append({item.id,item.path,item.kind});
    for(const auto& path:inlineModels)targets.append({path,path,"model",true});
    if(queue)queue->setItems(targets);
    syncDemand();
}
QStringList OverviewGrid::workingIds() const { return queue?queue->workingIds():QStringList{}; }
bool OverviewGrid::backgroundAllowed() const { return queue && queue->backgroundAllowed(); }
void OverviewGrid::selectionDemand(QStringList ids,bool open) {
    selectionIds=std::move(ids);selectionOpen=open;syncDemand();
}
void OverviewGrid::syncDemand() {
    if(!queue) {
        if(isVisible())for(const auto& id:visibleIds())keys[id]=keyFor?keyFor(id):QString();
        pruneKeys();return;
    }
    const bool enabled=window()->isVisible() && !window()->isMinimized();
    // Reparenting clears the viewport keys. Active Gallery images already have
    // a cached thumbnail and are deliberately excluded from queue callbacks.
    if(compact && isVisible() && keyFor) {
        for(const auto& id:visibleIds())if(active.contains(id) && !keys.contains(id)) {
            keys.insert(id,keyFor(id));
            syncProtectedThumbnails();
            updateTile(id);
        }
    }
    auto excluded=active;
    if(selectionOpen)for(const auto& id:selectionIds)excluded.remove(id);
    queue->demand(selectionOpen?selectionIds:inlineModels+(isVisible()?visibleIds():QStringList{}),selectionOpen?QStringList{}:nearby,excluded,
        enabled && (selectionOpen || isVisible() || (hasWarmItems && warmEnabled)),!selectionOpen && hasWarmItems && warmReady && warmEnabled);
    thumbnailState();
}
void OverviewGrid::thumbnailState() {
    const auto previous=loading; loading=queue->loadingIds();
    const auto visibleList=visibleIds();
    const QSet<QString> visible(visibleList.begin(),visibleList.end());
    bool animate=false;
    for(const auto& id:loading)if(isVisible() && visible.contains(id)) { animate=true; break; }
    if(animate && !spinner.isActive()) { spinClock.start(); spinner.start(); } else if(!animate)spinner.stop();
    for(const auto& id:previous-loading)updateTile(id);
    for(const auto& id:loading-previous)updateTile(id);
}
void OverviewGrid::invalidate() { keys.clear(); syncProtectedThumbnails(); if(queue)queue->refresh(true); viewport()->update(); syncDemand(); }
void OverviewGrid::refresh() {
    if(isVisible())for(const auto& id:visibleIds())keys[id]=keyFor?keyFor(id):QString();
    pruneKeys(); if(queue)queue->refresh(); viewport()->update(); syncDemand();
}
void OverviewGrid::resizeEvent(QResizeEvent* e) {
    QAbstractScrollArea::resizeEvent(e);
    if(reflowing)return;
    reflow(scrollAnchor()); syncDemand(); if(viewportChanged)viewportChanged();
}
void OverviewGrid::showEvent(QShowEvent* e) { QAbstractScrollArea::showEvent(e); reflow(scrollAnchor()); syncDemand(); if(selectionOnly && viewportChanged)viewportChanged(); }
void OverviewGrid::hideEvent(QHideEvent* e) { keys.clear(); syncProtectedThumbnails(); hover=-1; hoverPosition={-1,-1}; spinner.stop(); QAbstractScrollArea::hideEvent(e); syncDemand(); }
void OverviewGrid::scrollContentsBy(int,int) {
    // Repaint from the logical scroll origin instead of shifting rounded device
    // pixels, which can drift relative to later partial paints at fractional DPR.
    syncHeadingButtons(); viewport()->update();
}
void OverviewGrid::mousePressEvent(QMouseEvent* e) {
    if (e->button()!=Qt::LeftButton) return;
    setFocus(Qt::MouseFocusReason);
    for (int i=0;i<items.size();++i) if (tile(i).contains(e->position().toPoint())) {
        const auto id=items[i].id;
        if(items[i].bundleSize) {
            const auto project=items[i].project;
            QTimer::singleShot(0,this,[this,project] { if(galleryRequested)galleryRequested(project); });
            return;
        }
        if (!selectionOnly && (checkbox(i).contains(e->position().toPoint()) || (e->modifiers() & (Qt::ControlModifier|Qt::ShiftModifier)))) {
            if (marked) marked(id,e->modifiers());
            return;
        }
        // Defer navigation until the event receiver has finished dispatching.
        QTimer::singleShot(0,this,[this,id] { if (activated) activated(id); }); return;
    }
}
void OverviewGrid::mouseMoveEvent(QMouseEvent* e) {
    updateHover(e->position().toPoint());
}
void OverviewGrid::updateHover(QPoint position) {
    const bool wasOverCheckbox=hover>=0 && checkbox(hover).contains(hoverPosition);
    hoverPosition=position;
    int next=-1;
    if(viewport()->rect().contains(position))for(int i=0;i<items.size();++i)if(tile(i).contains(position)) { next=i; break; }
    if(hover!=next) { const auto previous=hover; hover=next; if(previous>=0)viewport()->update(paintArea(previous)); if(hover>=0)viewport()->update(paintArea(hover)); }
    else if(hover>=0 && wasOverCheckbox!=checkbox(hover).contains(position))viewport()->update(paintArea(hover));
}
void OverviewGrid::contextMenuEvent(QContextMenuEvent* event) {
    if(fileMenuRequested) {
        const bool keyboard=event->reason()==QContextMenuEvent::Keyboard;
        for(int i=0;i<items.size();++i) {
            const auto rect=tile(i);
            if(keyboard ? items[i].id==current : rect.contains(event->pos())) {
                const auto position=keyboard?viewport()->mapToGlobal(rect.center()):event->globalPos();
                if(items[i].bundleSize) {
                    if(organizeRequested)organizeRequested(items[i].project,position);
                } else fileMenuRequested(items[i].id,position);
                event->accept(); return;
            }
        }
    }
    for(const auto& heading:headings)if(heading.rect.translated(0,-verticalScrollBar()->value()).contains(event->pos())) {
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
    int at=0;
    for (int i=0;i<items.size();++i) if (items[i].id==current) { at=i; break; }
    const auto id=items[std::clamp(at+delta,0,int(items.size()-1))].id;
    select(id,true);
    if (selected) selected(id);
}
void OverviewGrid::keyPressEvent(QKeyEvent* e) {
    const bool open=e->key()==Qt::Key_Return || e->key()==Qt::Key_Enter || e->key()==Qt::Key_Space;
    if(open)for(const auto& item:items)if(item.id==current && item.bundleSize) {
        const auto project=item.project;
        if(galleryRequested && !(e->modifiers() & Qt::ControlModifier))galleryRequested(project);
        return;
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
    for (int i=0;i<items.size();++i) if (tile(i).intersects(viewport()->rect())) {
        const auto r=tile(i); const auto origin=viewport()->mapTo(window,r.topLeft());
        const auto box=checkbox(i); const auto boxOrigin=viewport()->mapTo(window,box.topLeft());
        visible.append(QJsonObject{{"id",items[i].id},{"project",items[i].project},{"x",origin.x()},{"y",origin.y()},{"width",r.width()},{"height",r.height()},
            {"viewed",items[i].viewed},{"bundle_size",items[i].bundleSize},{"label",items[i].label},
            {"thumbnail_ready",!cache->peekThumbnail(keys.value(items[i].id)).isNull()},
            {"checked",!items[i].bundleSize && checked.contains(items[i].id)},
            {"checkbox",items[i].bundleSize?QJsonObject{}:QJsonObject{{"x",boxOrigin.x()},{"y",boxOrigin.y()},{"width",box.width()},{"height",box.height()}}}});
    }
    QJsonArray groups;
    for(const auto& heading:headings) {
        QJsonObject group{{"id",heading.id},{"label",heading.label},{"nested",heading.nested}};
        const auto buttons=headingButtons.value(heading.id);
        for(const auto& action:{std::pair{"gallery_button",buttons.gallery},std::pair{"close_button",buttons.close}}) {
            if(const auto* button=action.second;button && button->isVisible()) {
                const auto origin=button->mapTo(window,QPoint());
                group[action.first]=QJsonObject{{"x",origin.x()},{"y",origin.y()},{"width",button->width()},{"height",button->height()}};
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
    const auto origin=viewport()->mapTo(window,QPoint());
    result["viewport"]=QJsonObject{{"x",origin.x()},{"y",origin.y()},{"width",viewport()->width()},{"height",viewport()->height()}};
    result["scroll"]=verticalScrollBar()->value(); result["scroll_max"]=verticalScrollBar()->maximum();
    result["loading_id"]=loading.isEmpty()?QString():*loading.begin(); result["spinner_active"]=spinner.isActive();
    return result;
}
