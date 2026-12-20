#include "overview_grid.h"
#include "theme.h"
#include <QApplication>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonArray>
#include <QMouseEvent>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <iostream>
#include <stdexcept>

static void require(bool ok,const QString& error) { if(!ok)throw std::runtime_error(error.toStdString()); }
static QList<preview::LibrarySource> sources(const QList<OverviewGrid::Item>& items) {
    QList<preview::LibrarySource> result;
    for(const auto& item:items)result.append({item.id,item.label,item.project,item.path,item.kind});
    return result;
}
static void settle(int ms) {
    QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec();
}
static void bundleNavigation() {
    preview::PreviewCache cache;
    OverviewGrid grid(&cache,{},nullptr,true);
    grid.resize(760,440);
    QList<OverviewGrid::Item> rows{
        {"a","Halberd","a.png","image","ships","Ships","game","Game",true},
        {"b","Hammer","b.png","image","ships","Ships","game","Game"},
        {"c","Rock","c.png","image","props","Props","game","Game"}};
    grid.setItems(rows,"b",true,false,false,true);
    require(grid.itemCount()==2 && grid.selectedId()=="a","Selected member lost its cover");
    const auto state=grid.describe(&grid);
    require(state["groups"].toArray().size()==1,"Sibling cards must share a heading");
    const auto cover=state["tiles"].toArray().first().toObject();
    require(cover["label"]=="Ships" && cover["bundle_size"]==2 && !cover["viewed"].toBool(),"Bad cover metadata");
    for(const auto& mode:{QString("dark"),QString("light"),QString("dark")}) {
        Theme::apply(mode);
        const auto corner=grid.viewport()->grab().toImage().pixelColor(1,1);
        require((corner.lightness()<128)==(mode=="dark"),"Overview retained the previous palette");
        auto* action=grid.viewport()->findChild<QToolButton*>("overviewGalleryButton");
        require(action && action->height()>=26,"Missing project action");
        const auto button=action->grab().toImage().pixelColor(5,action->height()/2);
        require((button.lightness()<128)==(mode=="dark"),"Project action retained the previous palette");
        require(grid.selectedId()=="a" && grid.itemCount()==2,"Theme change reset the gallery");
    }
    Theme::apply("auto");
    QString gallery;
    grid.galleryRequested=[&](const QString& id) { gallery=id; };
    QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
    QApplication::sendEvent(&grid,&enter);
    require(gallery=="ships","Enter did not open the bundle");
    gallery.clear();
    const QPointF center(cover["x"].toInt()+40,cover["y"].toInt()+40);
    QMouseEvent click(QEvent::MouseButtonPress,center,center,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(grid.viewport(),&click); settle(1);
    require(gallery=="ships","Click did not open the bundle");
    grid.setSearchText("hammer","a");
    require(grid.itemCount()==1 && grid.firstId()=="b","Hidden member not searchable");
    grid.setSearchText({},"b");
    require(grid.itemCount()==2 && grid.selectedId()=="a","Clearing search lost bundle");
    grid.setItems(rows,"b",true,false,false,false);
    require(grid.itemCount()==3 && grid.selectedId()=="b","Gallery retained collapsed rows");

    for(auto& item:rows) { item.parent.clear(); item.parentLabel.clear(); }
    rows.append({"d","Tree","d.png","image","props","Props"});
    grid.setItems(rows,"a",true,false,false,true);
    const auto cards=grid.describe(grid.viewport())["tiles"].toArray();
    require(cards.size()==2 && cards[0].toObject()["y"]==cards[1].toObject()["y"],
            "Standalone project covers failed to share a row");
    QString organized;
    grid.organizeRequested=[&](const QString& id,const QPoint&){ organized=id; };
    const auto second=cards[1].toObject();
    const QPoint heading(second["x"].toInt()+42,second["y"].toInt()-18);
    QContextMenuEvent context(QContextMenuEvent::Mouse,heading,grid.viewport()->mapToGlobal(heading));
    QApplication::sendEvent(grid.viewport(),&context);
    require(organized=="props","Second column targeted the wrong project");
}
static void suspensionAndDebounce() {
    QTemporaryDir root; require(root.isValid(),"Cannot create dispatch fixture");
    qputenv("ASSET_PREVIEW_SMALL_CACHE",root.filePath("cache").toUtf8());
    qputenv("ASSET_PREVIEW_TEXTURE_CACHE",root.filePath("textures").toUtf8());
    QImage image(64,64,QImage::Format_RGBA8888); image.fill(Qt::cyan);
    const auto path=root.filePath("image.png"); require(image.save(path),"Cannot write fixture");
    preview::PreviewCache cache; QWidget window; window.resize(500,260);
    OverviewGrid grid(&cache,{},&window); grid.setGeometry(window.rect());
    grid.keyFor=[&](const QString&) { return preview::sourceCacheKey("fixture",path); };
    grid.setItems({{"image","Image",path,"image",{},{}}},"image");
    window.show(); settle(5); grid.hide(); settle(40);
    require(cache.metrics()["entries"].toInt()==0,"Hidden grid dispatched a pending thumbnail");
    require(!grid.describe(&grid)["worker_active"].toBool(),"Hidden grid retained work");
    grid.show(); settle(5); grid.refresh();
    settle(10); require(cache.metrics()["entries"].toInt()==0,"Refresh bypassed viewport debounce");
    QElapsedTimer clock; clock.start();
    while(grid.describe(&grid)["worker_active"].toBool() && clock.elapsed()<2000)settle(2);
    require(cache.metrics()["entries"].toInt()==1,"Reentry did not complete");
    window.showMinimized(); grid.invalidate();
    require(!grid.describe(&grid)["worker_active"].toBool(),"Minimized grid retained dispatch");
    window.showNormal(); grid.invalidate(); settle(60);
    require(!grid.describe(&grid)["worker_active"].toBool(),"Restore did not settle");
    std::cout<<"Debounce, hide/reentry and minimize/restore passed\n";
}
static void stableThumbnails() {
    QTemporaryDir root; require(root.isValid(),"Cannot create paint fixture");
    qputenv("ASSET_PREVIEW_SMALL_CACHE",root.filePath("cache").toUtf8());
    qputenv("ASSET_PREVIEW_TEXTURE_CACHE",root.filePath("textures").toUtf8());
    QImage image(160,100,QImage::Format_RGBA8888); image.fill(QColor(40,130,210));
    const auto path=root.filePath("source.png"); require(image.save(path),"Cannot write paint fixture");
    preview::PreviewCache cache;
    QWidget window; window.resize(580,430);
    OverviewGrid grid(&cache,root.path(),&window); grid.setGeometry(window.rect());
    QMap<QString,QString> identities;
    QList<OverviewGrid::Item> items{{"slow","Slow import",path,"model","a","First project"}};
    identities["slow"]="slow";
    for(int i=0;i<30;++i) {
        const auto id=QString("cached-%1").arg(i);
        identities[id]=id; cache.putThumbnail(id,image);
        items.append({id,"Cached reference "+id,path,"image",i<12?"a":"b",i<12?"First project":"Second project"});
    }
    grid.keyFor=[&](const QString& id) { return identities.value(id); };
    grid.configFor=[](const QString&) { return QJsonObject{{"kind","model"}}; };
    grid.setItems(items,"cached-0",true); window.show();
    QElapsedTimer timer; timer.start();
    while(!grid.describe(&grid)["worker_pid"].toDouble() && timer.elapsed()<2000)settle(1);
    require(grid.describe(&grid)["worker_pid"].toDouble()>0,"Slow import fixture did not start");
    const auto sample=[&](const QString& id) {
        for(const auto& value:grid.describe(grid.viewport())["tiles"].toArray()) {
            const auto tile=value.toObject(); if(tile["id"].toString()!=id)continue;
            return grid.viewport()->grab().toImage().pixelColor(tile["x"].toInt()+tile["width"].toInt()/2,tile["y"].toInt()+40);
        }
        throw std::runtime_error("Expected cached tile is offscreen");
    };
    const auto color=QColor(40,130,210);
    require(sample("cached-0")==color,"Cached tiles waited behind a slow thumbnail job");
    grid.refresh();
    require(sample("cached-0")==color,"Refresh flashed a cached tile to a placeholder");
    grid.verticalScrollBar()->setValue(20);
    require(sample("cached-0")==color,"Scrolling flashed an overlapping cached tile");
    window.resize(600,450); grid.setGeometry(window.rect());
    require(sample("cached-0")==color,"Resizing flashed a cached tile");
    items[1].label="Renamed reference"; grid.setItems(items,"cached-0",true);
    require(sample("cached-0")==color,"Metadata update flashed a cached tile");
    image.fill(QColor(180,80,60)); cache.putThumbnail("replacement",image); identities["cached-0"]="replacement";
    grid.refresh();
    require(sample("cached-0")==QColor(180,80,60),"Refresh did not validate a changed visible source");
    grid.verticalScrollBar()->setValue(grid.verticalScrollBar()->maximum()); settle(40);
    image.fill(Qt::green); cache.putThumbnail("offscreen-replacement",image); identities["cached-0"]="offscreen-replacement";
    grid.verticalScrollBar()->setValue(0); settle(40);
    require(sample("cached-0")==QColor(Qt::green),"Returning to an unwatched source reused its stale key");
    grid.hide();
    std::cout<<"Cached thumbnails survive slow jobs, refresh, scroll, resize and metadata changes; sources revalidate\n";
}
static void largeCollectionWarming() {
    QTemporaryDir root; require(root.isValid(),"Cannot create large collection fixture");
    qputenv("ASSET_PREVIEW_SMALL_CACHE",root.filePath("cache").toUtf8());
    qputenv("ASSET_PREVIEW_TEXTURE_CACHE",root.filePath("textures").toUtf8());
    QImage source(160,100,QImage::Format_RGBA8888); source.fill(Qt::cyan);
    const auto path=root.filePath("tile.png"); require(source.save(path),"Cannot write tile");
    preview::PreviewCache cache;
    OverviewGrid grid(&cache,root.path());
    grid.resize(490,360);
    QList<OverviewGrid::Item> items;
    for(int i=0;i<600;++i) {
        const auto id=QString("tile-%1").arg(i);
        items.append({id,id,path,i==400?"video":"image",{},{}});
    }
    QSet<QString> prepared;
    grid.keyFor=[&](const QString& id) {
        prepared.insert(id);
        return QString::fromLatin1(preview::sha256(id.toUtf8()).toHex());
    };
    auto drain=[&] {
        QElapsedTimer clock; clock.start();
        while(grid.describe(&grid)["worker_active"].toBool() && clock.elapsed()<5000)settle(5);
        const auto state=grid.describe(&grid);
        require(!state["worker_active"].toBool() && state["visible_ready"].toBool(),"Large collection did not settle");
        return state["decoded"].toInt();
    };
    grid.setItems(items,"tile-0");
    grid.warmItems(sources(items),{"tile-350"},{},true,true);
    grid.show();
    const int decoded=drain();
    const int visible=grid.visibleIds().size();
    require(visible>0 && decoded==visible+3 && prepared.size()==decoded,"Expected two adjacent tiles and a project neighbor");
    require(prepared.contains("tile-350") && !prepared.contains("tile-400"),"Distant video prepared or project neighbor skipped");
    prepared.clear();
    grid.verticalScrollBar()->setValue(grid.verticalScrollBar()->maximum());
    const int scrolled=drain();
    require(prepared.contains("tile-599") && !prepared.contains("tile-400"),"Scroll did not move local demand");
    require(scrolled==decoded+grid.visibleIds().size()+2,"Unexpected work after scrolling");
    grid.verticalScrollBar()->setValue(0);
    require(drain()==scrolled,"Scrolling back lost cached tiles");
    items=items.mid(0,20);
    grid.setItems(items,"tile-0");
    grid.warmItems(sources(items),{},{},true,true);
    drain();
    require(prepared.contains("tile-19"),"All-open warming did not resume after shrinking");
    std::cout<<"Oversized collection warms adjacent and project tiles, then follows scrolling and shrink\n";
}
static void hoverAfterOverflowWarming() {
    QTemporaryDir root; require(root.isValid(),"Cannot create overflow hover fixture");
    qputenv("ASSET_PREVIEW_SMALL_CACHE",root.filePath("cache").toUtf8());
    qputenv("ASSET_PREVIEW_TEXTURE_CACHE",root.filePath("textures").toUtf8());
    const QColor thumbColor(35,175,95);
    QImage source(64,64,QImage::Format_RGBA8888); source.fill(thumbColor);
    const auto path=root.filePath("tile.png"); require(source.save(path),"Cannot write overflow hover image");
    preview::PreviewCache cache;
    QWidget window; window.resize(400,710);
    OverviewGrid grid(&cache,root.path(),&window);
    grid.setGeometry(window.rect());
    grid.setCompact(true); // Gallery strip layout
    QList<OverviewGrid::Item> items;
    QMap<QString,QString> identities;
    items.reserve(300);
    for(int i=0;i<300;++i) {
        const auto id=QString("img-%1").arg(i);
        identities[id]=QString::fromLatin1(preview::sha256(id.toUtf8()).toHex());
        items.append({id,"Image "+id,path,"image",QString("proj-%1").arg(i/20),QString("Project %1").arg(i/20)});
    }
    grid.keyFor=[&](const QString& id) { return identities.value(id); };
    grid.setItems(items,"img-0",false);
    grid.warmItems(sources(items),{},{},true,true);
    window.show();
    QElapsedTimer clock; clock.start();
    while((!grid.describe(&grid)["visible_ready"].toBool() || grid.describe(&grid)["worker_active"].toBool()) && clock.elapsed()<20000)
        settle(5);
    require(!grid.describe(&grid)["worker_active"].toBool(),"300-item warming did not settle");
    require(grid.describe(&grid)["visible_ready"].toBool(),"Visible tiles were not ready after 300-item warming");
    // Simulate full-image unloads in Gallery trying to evict RAM entries.
    for(int i=0;i<5;++i) {
        QImage payload(4096,2048,QImage::Format_RGBA8888); payload.fill(Qt::magenta);
        cache.put(QString::fromLatin1(preview::sha256(QByteArray("full-")+QByteArray::number(i)).toHex()),{std::move(payload),{4096,2048},{}});
    }
    const auto visibleTiles=grid.describe(grid.viewport())["tiles"].toArray();
    require(!visibleTiles.isEmpty(),"Expected visible Gallery tiles");
    const auto hasThumbPixel=[&](const QJsonObject& tile) {
        const auto capture=grid.viewport()->grab().toImage();
        const auto pixel=capture.pixelColor(tile["x"].toInt()+tile["width"].toInt()/2,tile["y"].toInt()+36);
        // The sampled thumbnail must still be green rather than the placeholder surface.
        return pixel.green()>130 && pixel.green()>pixel.red()+60 && pixel.green()>pixel.blue()+30;
    };
    for(const auto& value:visibleTiles) {
        const auto tile=value.toObject();
        require(tile["thumbnail_ready"].toBool(),"Visible tile lost RAM thumbnail before hover: "+tile["id"].toString());
        const QPointF center(tile["x"].toInt()+tile["width"].toInt()/2,tile["y"].toInt()+36);
        QMouseEvent move(QEvent::MouseMove,center,center,Qt::NoButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(grid.viewport(),&move);
        settle(5);
        require(hasThumbPixel(tile),"Mousing over visible tile removed its thumbnail: "+tile["id"].toString());
    }
    // Even if RAM is cleared externally (transient memory pressure), painting/hover
    // triggers bounded async recovery from disk instead of permanently leaving a placeholder.
    cache.clear(false);
    const auto first=visibleTiles.first().toObject();
    const QPointF firstCenter(first["x"].toInt()+first["width"].toInt()/2,first["y"].toInt()+36);
    QMouseEvent recoverMove(QEvent::MouseMove,firstCenter,firstCenter,Qt::NoButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(grid.viewport(),&recoverMove);
    clock.restart();
    while((!grid.describe(&grid)["visible_ready"].toBool() || grid.describe(&grid)["worker_active"].toBool()) && clock.elapsed()<5000)
        settle(5);
    require(hasThumbPixel(first),"Visible tile did not recover its thumbnail after external RAM clear");
    grid.hide();
    std::cout<<"Hover over visible thumbnails survives >256-item warming, payload unloads and external RAM clear recovery\n";
}
static void visibleRangeHitTestingAndPooling() {
    preview::PreviewCache cache;
    QWidget window; window.resize(780,460);
    OverviewGrid grid(&cache,{},&window,false);
    grid.setGeometry(window.rect());
    QList<OverviewGrid::Item> items;
    items.reserve(600);
    for(int i=0;i<600;++i) {
        const int proj=i/10;
        const QString parent=(proj%5==4)?QString("root-%1").arg(proj/5):QString();
        const QString parentLabel=parent.isEmpty()?QString():QString("Root %1").arg(proj/5);
        items.append({QString("item-%1").arg(i),QString("Preview %1").arg(i),QString("p/%1.png").arg(i),"image",
                      QString("proj-%1").arg(proj),QString("Project %1").arg(proj),parent,parentLabel,(i%2)==0});
    }
    grid.setItems(items,"item-0",true,false,false,false);
    window.show(); settle(5);

    const auto checkVisibleMatchesDescribe=[&](const QString& label) {
        const auto ids=grid.visibleIds();
        const auto tiles=grid.describe(grid.viewport())["tiles"].toArray();
        require(ids.size()==tiles.size(),"visibleIds count mismatch in "+label);
        for(int i=0;i<ids.size();++i)
            require(ids[i]==tiles[i].toObject()["id"].toString(),"visibleIds order mismatch in "+label);
    };

    const int scrollMax=grid.verticalScrollBar()->maximum();
    require(scrollMax>0,"Expected scrollable grouped overview");
    QString galleryClicked,closedGroup;
    grid.galleryRequested=[&](const QString& id) { galleryClicked=id; };
    grid.closeGroupRequested=[&](const QString& id) { closedGroup=id; };

    for(int step=0;step<=10;++step) {
        grid.verticalScrollBar()->setValue(int((qint64(step)*scrollMax)/10));
        checkVisibleMatchesDescribe(QString("grouped-step-%1").arg(step));
    }
    // Pooled heading buttons stay bounded instead of allocating a pair per project.
    const auto allButtons=grid.viewport()->findChildren<QToolButton*>();
    require(!allButtons.isEmpty() && allButtons.size()<40,"Heading button pool grew unbounded");

    // Scroll to the middle, verify pooled button clicks dispatch the currently bound heading ID.
    grid.verticalScrollBar()->setValue(scrollMax/2);
    const auto midState=grid.describe(grid.viewport());
    QString boundGroupId;
    QRect galleryRect,closeRect;
    for(const auto& value:midState["groups"].toArray()) {
        const auto group=value.toObject();
        if(group.contains("gallery_button") && group.contains("close_button")) {
            boundGroupId=group["id"].toString();
            const auto g=group["gallery_button"].toObject();
            const auto c=group["close_button"].toObject();
            galleryRect=QRect(g["x"].toInt(),g["y"].toInt(),g["width"].toInt(),g["height"].toInt());
            closeRect=QRect(c["x"].toInt(),c["y"].toInt(),c["width"].toInt(),c["height"].toInt());
            break;
        }
    }
    require(!boundGroupId.isEmpty(),"No visible heading button found at mid-scroll");
    for(auto* button:grid.viewport()->findChildren<QToolButton*>()) {
        if(!button->isVisible())continue;
        if(button->geometry()==galleryRect) button->click();
        else if(button->geometry()==closeRect) button->click();
    }
    settle(10);
    require(galleryClicked==boundGroupId,"Pooled gallery button dispatched stale group: "+galleryClicked+" vs "+boundGroupId);
    require(closedGroup==boundGroupId,"Pooled close button dispatched stale group: "+closedGroup+" vs "+boundGroupId);

    // Hit testing on scrolled tile, checkbox, gap, and context menus.
    QString activatedId,markedId,menuId,organizedId;
    grid.activated=[&](const QString& id) { activatedId=id; };
    grid.marked=[&](const QString& id,Qt::KeyboardModifiers) { markedId=id; };
    grid.fileMenuRequested=[&](const QString& id,const QPoint&) { menuId=id; };
    grid.organizeRequested=[&](const QString& id,const QPoint&) { organizedId=id; };

    const auto midTiles=midState["tiles"].toArray();
    require(midTiles.size()>=2,"Expected multiple visible tiles at mid-scroll");
    const auto tile0=midTiles[0].toObject();
    const auto tile1=midTiles[1].toObject();
    const QPointF tile0Center(tile0["x"].toInt()+tile0["width"].toInt()/2,tile0["y"].toInt()+tile0["height"].toInt()/2);
    QMouseEvent tileClick(QEvent::MouseButtonPress,tile0Center,tile0Center,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(grid.viewport(),&tileClick); settle(10);
    require(activatedId==tile0["id"].toString(),"Left-click hit test missed scrolled tile");

    activatedId.clear();
    const auto box=tile0["checkbox"].toObject();
    const QPointF boxCenter(box["x"].toInt()+box["width"].toInt()/2,box["y"].toInt()+box["height"].toInt()/2);
    QMouseEvent checkClick(QEvent::MouseButtonPress,boxCenter,boxCenter,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(grid.viewport(),&checkClick); settle(10);
    require(markedId==tile0["id"].toString() && activatedId.isEmpty(),"Checkbox hit test failed");

    // Clicking in horizontal gap between adjacent tiles on the same row must not hit either tile.
    if(tile0["y"].toInt()==tile1["y"].toInt() && tile1["x"].toInt()>tile0["x"].toInt()+tile0["width"].toInt()+2) {
        activatedId.clear(); markedId.clear();
        const QPointF gapPt((tile0["x"].toInt()+tile0["width"].toInt()+tile1["x"].toInt())/2,tile0["y"].toInt()+40);
        QMouseEvent gapClick(QEvent::MouseButtonPress,gapPt,gapPt,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(grid.viewport(),&gapClick); settle(10);
        require(activatedId.isEmpty() && markedId.isEmpty(),"Gap hit test activated a tile");
    }

    QContextMenuEvent tileCtx(QContextMenuEvent::Mouse,tile0Center.toPoint(),grid.viewport()->mapToGlobal(tile0Center.toPoint()));
    QApplication::sendEvent(grid.viewport(),&tileCtx);
    require(menuId==tile0["id"].toString(),"Context menu hit test missed scrolled tile");

    // Compact mode hides all heading buttons; restoring grouped non-compact shows them again.
    grid.setCompact(true);
    for(const auto& value:grid.describe(grid.viewport())["groups"].toArray())
        require(!value.toObject().contains("gallery_button"),"Compact mode leaked a visible heading button");
    grid.setCompact(false);
    checkVisibleMatchesDescribe("restored-non-compact");

    // Bundle-home context menu must work even without fileMenuRequested.
    grid.fileMenuRequested={};
    organizedId.clear();
    grid.setItems(items,"item-25",true,false,false,true);
    checkVisibleMatchesDescribe("bundle-home");
    const auto bundleTile=grid.describe(grid.viewport())["tiles"].toArray().first().toObject();
    require(bundleTile["bundle_size"].toInt()>0,"Expected bundle cover tile");
    const QPoint bundlePt(bundleTile["x"].toInt()+30,bundleTile["y"].toInt()+30);
    QContextMenuEvent bundleCtx(QContextMenuEvent::Mouse,bundlePt,grid.viewport()->mapToGlobal(bundlePt));
    QApplication::sendEvent(grid.viewport(),&bundleCtx);
    require(organizedId==bundleTile["project"].toString(),"Bundle context menu required fileMenuRequested");

    // Hovering a high-index tile then shrinking items must not index out of bounds.
    grid.setItems(items,"item-590",false,false,false,false);
    grid.verticalScrollBar()->setValue(grid.verticalScrollBar()->maximum());
    const auto tailTile=grid.describe(grid.viewport())["tiles"].toArray().last().toObject();
    const QPointF tailPt(tailTile["x"].toInt()+20,tailTile["y"].toInt()+20);
    QMouseEvent tailHover(QEvent::MouseMove,tailPt,tailPt,Qt::NoButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(grid.viewport(),&tailHover);
    grid.setItems(items.mid(0,2),"item-0",false,false,false,false);
    QMouseEvent afterShrink(QEvent::MouseMove,QPointF(20,20),QPointF(20,20),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(grid.viewport(),&afterShrink);
    checkVisibleMatchesDescribe("after-shrink");

    grid.hide();
    std::cout<<"Visible range, hit testing, pooled heading buttons and hover shrink checks passed\n";
}
int main(int argc,char** argv) {
    // Finite child fixture exercises a busy import without an engine or GPU.
    if(argc>1 && QString::fromLocal8Bit(argv[1])=="--thumbnail-job") { QThread::msleep(500); return 1; }
    QApplication app(argc,argv); app.setQuitOnLastWindowClosed(false);
    try { bundleNavigation(); visibleRangeHitTestingAndPooling(); suspensionAndDebounce(); stableThumbnails(); largeCollectionWarming(); hoverAfterOverflowWarming(); }
    catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
