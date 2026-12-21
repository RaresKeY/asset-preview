#include "thumbnail_queue.h"
#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <iostream>
#include <source_location>
#include <stdexcept>

static void require(bool ok,const char* message) { if(!ok)throw std::runtime_error(message); }
static void settle(int ms) { QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec(); }
template<class F> static void until(F condition,int limit=4000,std::source_location where=std::source_location::current()) {
    QElapsedTimer clock; clock.start();
    while(!condition() && clock.elapsed()<limit)settle(2);
    if (!condition()) throw std::runtime_error("Queue condition timed out at line "+std::to_string(where.line()));
}
int main(int argc,char** argv) {
    if(argc>1 && QString::fromLocal8Bit(argv[1])=="--thumbnail-job") {
        QCoreApplication app(argc,argv);
        const QDir job(QString::fromLocal8Bit(argv[2]));
        QFile request(job.filePath("request.json"));
        if (!request.open(QIODevice::ReadOnly)) return 1;
        const auto release=QJsonDocument::fromJson(request.readAll()).object()["release"].toString();
        if (release.isEmpty()) QThread::msleep(500);
        else {
            QElapsedTimer deadline; deadline.start();
            while (!QFileInfo::exists(release) && deadline.elapsed()<8000) QThread::msleep(10);
            if (!QFileInfo::exists(release)) return 1;
        }
        QImage image(160,100,QImage::Format_RGBA8888); image.fill(Qt::red);
        return image.save(job.filePath("thumbnail.png"))?0:1;
    }
    QApplication app(argc,argv); app.setQuitOnLastWindowClosed(false);
    try {
        QTemporaryDir root; require(root.isValid(),"Missing scratch");
        qputenv("ASSET_PREVIEW_SMALL_CACHE",root.filePath("cache").toUtf8());
        qputenv("ASSET_PREVIEW_TEXTURE_CACHE",root.filePath("textures").toUtf8());
        preview::PreviewCache cache; ThumbnailQueue queue(&cache,root.path());
        QImage pixels(2048,2048,QImage::Format_RGBA8888); pixels.fill(QColor(30,140,220));
        const auto path=root.filePath("image.png"); require(pixels.save(path),"Cannot save pixels");
        QList<ThumbnailQueue::Item> items{{"model",path,"model"},{"first",path,"image"},{"second",path,"image"},
            {"background",path,"model"},{"urgent",path,"model"},{"alias",path,"image"},{"spare",path,"image"}};
        QMap<QString,QString> identities; for(const auto& item:items)identities[item.id]=item.id;
        QStringList visible{"model","first","second","alias"};
        for(int i=0;i<6;++i) {
            const auto id=QString("extra-%1").arg(i);
            items.append({id,path,"image"}); identities[id]=id; visible.append(id);
        }
        identities["alias"]="first";
        QStringList lookups;
        queue.keyFor=[&](const QString& id) { lookups.append(id); return identities.value(id); };
        const auto release=root.filePath("release-model");
        queue.configFor=[&](const QString& id) {
            QJsonObject config{{"kind","model"}};
            if (id=="model") config["release"]=release;
            return config;
        };
        bool refreshed=false; QElapsedTimer invalidated; QSet<QString> previous; QString failure;
        queue.activityChanged=[&] {
            if(!refreshed && queue.metrics()["decoded"].toInt()==1) {
                refreshed=true; previous=queue.loadingIds(); invalidated.start(); queue.refresh();
            } else if(refreshed && invalidated.elapsed()<20 && !(queue.loadingIds()-previous).isEmpty())
                failure="Completion bypassed a genuine source/viewport debounce";
        };
        queue.setItems(items); queue.demand(visible,{},{},true,true);
        settle(80); require(cache.peekThumbnail("spare").isNull(),"Background work bypassed the quiet period");
        until([&] { return queue.metrics()["decoded"].toInt()==8; });
        require(refreshed && failure.isEmpty(),"Completion bypassed the viewport debounce");
        require(queue.metrics()["worker_id"].toString()=="model","Images waited behind the model job");
        require(lookups.indexOf("first")<lookups.indexOf("model") && lookups.indexOf("second")<lookups.indexOf("model"),"Visible image preparation did not lead");
        require(queue.metrics()["image_peak"].toInt()==2,"Independent images did not overlap");
        require(!cache.peekThumbnail("first").isNull() && !cache.peekThumbnail("second").isNull(),"Images failed to publish");
        require(queue.metrics()["decoded"].toInt()==8,"An alias was decoded twice");
        {
            QFile gate(release);
            require(gate.open(QIODevice::WriteOnly),"Cannot release the model fixture");
        }
        until([&] { return queue.metrics()["worker_id"].toString()=="background"; });
        const auto backgroundPid=queue.metrics()["worker_pid"].toDouble(); require(backgroundPid>0,"No background child");
        queue.demand({"urgent"},{},{},true,true);
        until([&] { return queue.metrics()["worker_id"].toString()=="urgent"; });
        require(!QFileInfo::exists(QString("/proc/%1").arg(qint64(backgroundPid))),"Visible work did not preempt the exact background child");
        queue.demand({}, {}, {}, false, false); cache.clear();
        until([&] { return !queue.metrics()["worker_active"].toBool(); }); settle(550);
        require(cache.metrics()["entries"].toInt()==0,"Hidden completion repopulated the RAM cache");
        require(QDir(root.path()).entryList({"job-*"},QDir::Dirs|QDir::NoDotAndDotDot).isEmpty(),"Cancelled child scratch survived");
        // Only raster work in this phase. Warming is serial and uses spare
        // capacity, but its complete finite queue eventually fills the cache.
        items={{"first",path,"image"},{"second",path,"image"},{"alias",path,"image"},{"spare",path,"image"}};
        queue.setItems(items); queue.demand({}, {"spare"}, {}, true,true);
        until([&] { return !queue.metrics()["worker_active"].toBool(); });
        require(cache.metrics()["entries"].toInt()==3,"All-open warming did not finish or alias was duplicated");
        const auto before=queue.metrics()["decoded"].toInt();
        identities["first"]="replacement"; identities["alias"]="replacement"; queue.refresh();
        until([&] { return !queue.metrics()["worker_active"].toBool(); });
        require(!cache.peekThumbnail("replacement").isNull(),"Background source invalidation did not publish");
        require(queue.metrics()["decoded"].toInt()==before+1,"Source replacement decoded aliases more than once");
        queue.demand({}, {"spare"}, {"first","alias"}, true,true);
        identities["first"]="after-active-view"; identities["alias"]="after-active-view";
        queue.demand({}, {"spare"}, {}, true,true);
        until([&] { return !queue.metrics()["worker_active"].toBool(); });
        require(!cache.peekThumbnail("after-active-view").isNull(),"A departing active view retained its stale visual identity");
        cache.clear(true); queue.refresh(true);
        queue.demand({}, {"spare"}, {}, true,false);
        queue.demand({}, {"spare"}, {}, true,true); settle(350);
        require(cache.metrics()["entries"].toInt()==0,"Explicit clearing immediately refilled background cache");
        queue.demand({"first"},{},{},true,true);
        until([&] { return !queue.metrics()["worker_active"].toBool(); });
        require(!cache.peekThumbnail("after-active-view").isNull(),"Navigation did not resume after explicit clearing");
        require(queue.metrics()["image_worker_limit"].toInt()==2 && queue.metrics()["render_worker_limit"].toInt()==1,"Worker bounds changed");
        queue.demand({}, {}, {}, false,false);cache.clear(true);
        queue.setItems({{"document",path,"file"},{"clip",path,"video"}});
        identities["document"]="document-content";identities["clip"]="video-content";
        queue.demand({"document","clip"}, {}, {}, true,false);
        until([&] { return !queue.metrics()["worker_active"].toBool(); });
        require(!cache.peekThumbnail("document-content").isNull() && !cache.peekThumbnail("video-content").isNull(),"File/video demand did not use the finite serial content lane");
        // Warming past the 256-entry RAM limit must protect visible tiles, avoid
        // RAM eviction churn, populate disk for overflow items, and recover cleanly
        // if RAM (or RAM+disk) is cleared externally.
        queue.demand({}, {}, {}, false,false); cache.clear(true);
        QImage tiny(32,32,QImage::Format_RGBA8888); tiny.fill(QColor(50,170,90));
        const auto tinyPath=root.filePath("tiny.png"); require(tiny.save(tinyPath),"Cannot save tiny fixture");
        QList<ThumbnailQueue::Item> many;
        QStringList topVisible,bottomVisible;
        identities.clear();
        for(int i=0;i<300;++i) {
            const auto id=QString("many-%1").arg(i);
            const auto digest=QString::fromLatin1(preview::sha256(id.toUtf8()).toHex());
            many.append({id,tinyPath,"image"});
            identities[id]=digest;
            if(i<20)topVisible.append(id);
            if(i>=280)bottomVisible.append(id);
        }
        const auto evictionsBeforeMany=cache.metrics()["evictions"].toInteger();
        queue.setItems(many);
        queue.demand(topVisible,{},{},true,true);
        until([&] { return !queue.metrics()["worker_active"].toBool(); },20000);
        require(queue.metrics()["visible_ready"].toBool(),"Visible tiles were not ready after >256-item warming");
        for(const auto& id:topVisible)
            require(!cache.peekThumbnail(identities[id]).isNull(),"Background warming past 256 items evicted a visible thumbnail");
        require(cache.metrics()["entries"].toInt()<=preview::PreviewCache::EntryLimit,"RAM entry limit exceeded during >256-item warming");
        require(cache.metrics()["evictions"].toInteger()==evictionsBeforeMany,"Background warming past 256 items thrashed RAM evictions");
        require(cache.hasDiskThumbnail(identities["many-299"]),"Overflow background item was not warmed to disk");
        const auto decodedAfterWarm=queue.metrics()["decoded"].toInt();
        queue.demand(bottomVisible,{},{},true,true);
        until([&] { return !queue.metrics()["worker_active"].toBool(); },10000);
        require(queue.metrics()["decoded"].toInt()==decodedAfterWarm,"Scrolling to disk-warmed overflow items re-decoded instead of hydrating from disk");
        for(const auto& id:bottomVisible)
            require(!cache.peekThumbnail(identities[id]).isNull(),"Scrolled overflow visible tiles did not hydrate into RAM");
        // External RAM-only clear (e.g. transient memory pressure) must report
        // visible_ready=false and rehydrate from disk on recoverVisible().
        cache.clear(false);
        require(!queue.metrics()["visible_ready"].toBool(),"Cleared visible tiles still reported visible_ready=true");
        require(queue.needsRecovery("many-280",identities["many-280"]),"Cleared visible tile did not request recovery");
        queue.recoverVisible();
        until([&] { return !queue.metrics()["worker_active"].toBool(); },10000);
        require(queue.metrics()["decoded"].toInt()==decodedAfterWarm,"RAM-only recovery re-decoded instead of using disk");
        for(const auto& id:bottomVisible)
            require(!cache.peekThumbnail(identities[id]).isNull(),"RAM-only recovery did not restore visible thumbnail");
        require(queue.metrics()["visible_ready"].toBool(),"Visible readiness did not recover after RAM clear");
        // External RAM+disk clear must still allow previously succeeded tiles to decode again.
        cache.clear(true);
        queue.recoverVisible();
        until([&] { return !queue.metrics()["worker_active"].toBool(); },10000);
        require(queue.metrics()["decoded"].toInt()>=decodedAfterWarm+bottomVisible.size(),"RAM+disk clear recovery did not re-decode evicted visible tiles");
        for(const auto& id:bottomVisible)
            require(!cache.peekThumbnail(identities[id]).isNull(),"RAM+disk recovery did not restore visible thumbnail");

        // Regression 1: Alias ownership transfer on content render (m1 -> m2)
        // preserves the running child instead of cancelling when m1 leaves view.
        queue.demand({}, {}, {}, false, false); cache.clear(true);
        const auto releaseTransfer=root.filePath("release-transfer");
        identities.clear();
        identities["m1"]="shared-model-render";
        identities["m2"]="shared-model-render";
        queue.activityChanged={};
        queue.configFor=[&](const QString& id) {
            QJsonObject config{{"kind","model"}};
            if (id=="m1" || id=="m2") config["release"]=releaseTransfer;
            return config;
        };
        QStringList notifiedIds;
        queue.changed=[&](const QString& id,const QString& key) {
            if (key=="shared-model-render" && !cache.peekThumbnail(key).isNull()) notifiedIds.append(id);
        };
        queue.setItems({{"m1",path,"model"},{"m2",path,"model"}});
        queue.demand({"m1","m2"}, {}, {}, true, false);
        until([&] { return queue.metrics()["worker_id"].toString()=="m1" && queue.metrics()["worker_pid"].toDouble()>0; });
        const auto transferPid=queue.metrics()["worker_pid"].toDouble();
        queue.demand({"m2"}, {}, {}, true, false);
        until([&] { return queue.metrics()["worker_id"].toString()=="m2"; });
        require(queue.metrics()["worker_pid"].toDouble()==transferPid,"Surviving visible alias needlessly restarted the render child");
        {
            QFile gate(releaseTransfer);
            require(gate.open(QIODevice::WriteOnly),"Cannot release transfer fixture");
        }
        until([&] { return !queue.metrics()["worker_active"].toBool(); });
        require(!cache.peekThumbnail("shared-model-render").isNull(),"Transferred alias render did not publish");
        require(notifiedIds.contains("m2"),"Transferred alias was not notified on publication");
        queue.changed={};

        // Force navigation before the next alias has ever had its key prepared.
        // A shared path alone must not authorize publication under different settings.
        for (bool sameKey:{true,false}) {
            queue.demand({}, {}, {}, false, false); cache.clear(true);
            const auto gatePath=root.filePath(sameKey?"cold-match":"cold-mismatch");
            identities["m1"]=sameKey?"first-cold":"second-cold";
            identities["m2"]=sameKey?identities["m1"]:QStringLiteral("different-settings");
            queue.configFor=[gatePath](const QString&) {
                return QJsonObject{{"kind","model"},{"release",gatePath}};
            };
            queue.demand({"m1"}, {}, {}, true, false);
            until([&] { return queue.metrics()["worker_pid"].toDouble()>0; });
            const auto pid=queue.metrics()["worker_pid"].toDouble();
            queue.demand({"m2"}, {}, {}, true, false);
            until([&] { return queue.metrics()["worker_id"].toString()=="m2" && queue.metrics()["worker_pid"].toDouble()>0; });
            require((queue.metrics()["worker_pid"].toDouble()==pid)==sameKey,"Unprepared alias did not respect the complete render key");
            { QFile gate(gatePath); require(gate.open(QIODevice::WriteOnly),"Cannot release alias gate"); }
            until([&] { return !queue.metrics()["worker_active"].toBool(); });
            require(!cache.peekThumbnail(identities["m2"]).isNull(),"New visible alias did not receive its thumbnail");
            if (!sameKey) require(cache.peekThumbnail(identities["m1"]).isNull(),"Previous settings leaked a stale thumbnail");
        }

        // Regression 2: Background-to-foreground promotion prevents false
        // preemption by another visible content item ordered ahead of it.
        queue.demand({}, {}, {}, false, false); cache.clear(true);
        const auto releasePromote=root.filePath("release-promote");
        const auto releaseOther=root.filePath("release-other");
        {
            QFile gate(releaseOther);
            require(gate.open(QIODevice::WriteOnly),"Cannot prepare other model gate");
        }
        identities.clear();
        identities["bg-promote"]="bg-promote-key";
        identities["other-vis"]="other-vis-key";
        queue.configFor=[&](const QString& id) {
            QJsonObject config{{"kind","model"}};
            config["release"]=id=="bg-promote"?releasePromote:releaseOther;
            return config;
        };
        queue.setItems({{"other-vis",path,"model"},{"bg-promote",path,"model"}});
        queue.demand({}, {"bg-promote"}, {"other-vis"}, true, true);
        until([&] { return queue.metrics()["worker_id"].toString()=="bg-promote" && queue.metrics()["worker_pid"].toDouble()>0; });
        const auto promotePid=queue.metrics()["worker_pid"].toDouble();
        queue.demand({"other-vis","bg-promote"}, {}, {}, true, true);
        settle(60);
        require(queue.metrics()["worker_id"].toString()=="bg-promote" && queue.metrics()["worker_pid"].toDouble()==promotePid,
            "Promoted visible background render was falsely preempted");
        {
            QFile gate(releasePromote);
            require(gate.open(QIODevice::WriteOnly),"Cannot release promoted fixture");
        }
        until([&] { return !queue.metrics()["worker_active"].toBool(); });
        require(!cache.peekThumbnail("bg-promote-key").isNull() && !cache.peekThumbnail("other-vis-key").isNull(),
            "Promoted render and sibling visible model did not both publish");

        // Regression 3: Stale-key drift on completion re-dirties the item
        // instead of entering an infinite retry loop with the obsolete key.
        queue.demand({}, {}, {}, false, false); cache.clear(true);
        identities.clear();
        identities["drift"]="drift-v1";
        bool drifted=false;
        const int decodedBeforeDrift=queue.metrics()["decoded"].toInt();
        queue.activityChanged=[&] {
            if (!drifted && queue.loadingIds().contains("drift")) {
                drifted=true;
                identities["drift"]="drift-v2";
            }
        };
        queue.setItems({{"drift",path,"image"}});
        queue.demand({"drift"}, {}, {}, true, false);
        until([&] { return !queue.metrics()["worker_active"].toBool(); });
        require(drifted,"Stale-key drift fixture never triggered during decode");
        require(cache.peekThumbnail("drift-v1").isNull(),"Obsolete drifted key was published to cache");
        require(!cache.peekThumbnail("drift-v2").isNull(),"Refreshed key did not publish after stale-key drift");
        require(queue.metrics()["decoded"].toInt()==decodedBeforeDrift+1,"Stale-key drift looped or published twice");
        queue.activityChanged={};

        // Regression 4: Reentrant demand/clear inside changed() during publish()
        // must not invalidate iterators or crash.
        queue.demand({}, {}, {}, false, false); cache.clear(true);
        identities.clear();
        identities["re-a"]="reentrant-key";
        identities["re-b"]="reentrant-key";
        bool reentered=false;
        queue.changed=[&](const QString& id,const QString& key) {
            if (!reentered && id=="re-a" && key=="reentrant-key" && !cache.peekThumbnail(key).isNull()) {
                reentered=true;
                queue.demand({}, {}, {}, false, false);
            }
        };
        queue.setItems({{"re-a",tinyPath,"image"},{"re-b",tinyPath,"image"}});
        queue.demand({"re-a","re-b"}, {}, {}, true, false);
        until([&] { return !queue.metrics()["worker_active"].toBool(); });
        require(reentered && !queue.metrics()["enabled"].toBool(),"Reentrant disable inside changed() did not settle cleanly");
        queue.changed={};

        // Regression 5: Protected RAM capacity rejection for a nearby item must
        // not poison failed[] once the valid derivative is written to disk.
        queue.demand({}, {}, {}, false, false); cache.clear(true);
        QList<ThumbnailQueue::Item> fullSet;
        QStringList fullVisible;
        identities.clear();
        fullSet.reserve(preview::PreviewCache::EntryLimit+1);
        for (int i=0;i<preview::PreviewCache::EntryLimit;++i) {
            const auto id=QString("prot-%1").arg(i);
            const auto digest=QString::fromLatin1(preview::sha256(id.toUtf8()).toHex());
            fullSet.append({id,tinyPath,"image"});
            identities[id]=digest;
            fullVisible.append(id);
            cache.putThumbnail(digest,tiny);
        }
        const auto nearDigest=QString::fromLatin1(preview::sha256(QByteArray("near-cap")).toHex());
        fullSet.append({"near-cap",tinyPath,"image"});
        identities["near-cap"]=nearDigest;
        queue.setItems(fullSet);
        queue.demand(fullVisible,{"near-cap"},{},true,true);
        until([&] { return !queue.metrics()["worker_active"].toBool(); },10000);
        require(cache.hasDiskThumbnail(nearDigest),"Nearby item under protected capacity was not written to disk");
        const int decodedAfterProtectedCap=queue.metrics()["decoded"].toInt();
        queue.demand({"near-cap"},{},{},true,false);
        until([&] { return !queue.metrics()["worker_active"].toBool(); },5000);
        require(queue.metrics()["visible_ready"].toBool() && !cache.peekThumbnail(nearDigest).isNull(),
            "Nearby item rejected by protected RAM capacity was poisoned in failed[]");
        require(queue.metrics()["decoded"].toInt()==decodedAfterProtectedCap,
            "Nearby item hydrated from disk unnecessarily re-decoded");

        // A run of uncached models must not starve a later disk hit.
        queue.demand({}, {}, {}, false, false);
        cache.clear(false);
        {
            ThumbnailQueue waiting(&cache,root.path());
            QList<ThumbnailQueue::Item> models;
            QStringList order;
            for (int i=0;i<12;++i) {
                auto id=QString("pending-%1").arg(i);
                models.append({id,path,"model"});
                order.append(id);
            }
            const auto gate=root.filePath("hold-model");
            waiting.keyFor=[&](const QString& id) { return id==order.last()?nearDigest:id; };
            waiting.configFor=[&](const QString&) { return QJsonObject{{"kind","model"},{"release",gate}}; };
            waiting.setItems(models);
            waiting.demand(order,{},{},true,false);
            until([&] { return !cache.peekThumbnail(nearDigest).isNull(); });
            require(waiting.metrics()["worker_id"].toString()==order.first(),"Disk hit waited for renderer");
        }

        // Regression 6: Destructor teardown while image decodes and gated child
        // are actively running must kill child process group and clean scratch.
        {
            QTemporaryDir teardownRoot; require(teardownRoot.isValid(),"Missing teardown scratch");
            qint64 childPid=0;
            const auto neverRelease=teardownRoot.filePath("never-release");
            {
                ThumbnailQueue ephemeral(&cache,teardownRoot.path());
                ephemeral.keyFor=[](const QString& id) { return "teardown-"+id; };
                ephemeral.configFor=[&](const QString&) { return QJsonObject{{"kind","model"},{"release",neverRelease}}; };
                ephemeral.setItems({{"tm",path,"model"},{"ti1",path,"image"},{"ti2",path,"image"}});
                ephemeral.demand({"tm","ti1","ti2"},{},{},true,false);
                until([&] { return ephemeral.metrics()["worker_pid"].toDouble()>0; });
                childPid=qint64(ephemeral.metrics()["worker_pid"].toDouble());
            }
            require(childPid>0,"Teardown child never started");
#ifndef _WIN32
            require(!QFileInfo::exists(QString("/proc/%1").arg(childPid)),"Destructor left a live render child");
#endif
            require(QDir(teardownRoot.path()).entryList({"job-*"},QDir::Dirs|QDir::NoDotAndDotDot).isEmpty(),
                "Destructor left cancelled child scratch behind");
        }

        std::cout<<"Parallel image/model lanes, images first, deduplication, quiet warming, foreground preemption, hidden cancellation, freshness, ownership transfer, drift recovery, reentrancy, protected capacity and teardown passed\n";
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
