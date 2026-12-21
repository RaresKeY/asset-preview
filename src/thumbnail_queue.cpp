#include "thumbnail_queue.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRunnable>
#include <QTemporaryDir>
#include <QThread>
#include <algorithm>
#include <csignal>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "windows_job.h"
#else
#ifdef __linux__
#include <sys/prctl.h>
#include <sys/syscall.h>
#elif defined(Q_OS_MACOS)
#include <pthread/qos.h>
#endif
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace {
constexpr int ImageWorkers=2,BackgroundDelay=250;
bool isBackgroundSupportedKind(const QString& kind) {
#ifdef ASSET_PREVIEW_CORE_ONLY
    return kind=="image" || kind=="file";
#else
    return kind=="image" || kind=="model" || kind=="material" || kind=="file" || kind=="video";
#endif
}
QImage smallImage(const QString& path,QSize bound) {
    const QFileInfo file(path);
    if (!file.isFile() || file.size()>16*1024*1024) return {};
    QImageReader reader(path); reader.setAutoTransform(true);
    const auto fmt=reader.format().toLower();
    if (fmt!="png" && fmt!="jpeg" && fmt!="webp" && fmt!="bmp" && fmt!="tiff") return {};
    const auto size=reader.size(); const auto format=reader.imageFormat();
    const int bytes=format==QImage::Format_Invalid?16:std::max(4,int(QImage::toPixelFormat(format).bitsPerPixel()+7)/8);
    if (!size.isValid() || qint64(size.width())*size.height()*bytes>32*1024*1024) return {};
    if (size.width()>bound.width() || size.height()>bound.height())
        reader.setScaledSize(size.scaled(bound,Qt::KeepAspectRatio).expandedTo({1,1}));
    QImage image=reader.read();
    if (image.isNull()) return {};
    if (image.format()!=QImage::Format_RGBA8888) image.convertTo(QImage::Format_RGBA8888);
    return image;
}
}
ThumbnailQueue::ThumbnailQueue(preview::PreviewCache* store,QString path,QObject* parent)
    :QObject(parent),cache(store),root(std::move(path)),alive(std::make_shared<std::atomic_bool>(true)) {
    pool.setMaxThreadCount(ImageWorkers); pool.setExpiryTimeout(1000); pool.setThreadPriority(QThread::LowPriority);
    dispatch.setSingleShot(true); deadline.setSingleShot(true);
    connect(&dispatch,&QTimer::timeout,this,[this] { debouncePending=false; work(); });
    connect(&deadline,&QTimer::timeout,this,[this] { timedOut=true; cancelRender(false); });
    quiet.start();
}
ThumbnailQueue::~ThumbnailQueue() {
    // Flip alive before joining the pool so workers never touch QObject/event-loop
    // state during teardown and never race with ~QObject().
    alive->store(false,std::memory_order_release);
    dispatch.stop();
    deadline.stop();
    for (auto& job:decodes) job.cancelled->store(true,std::memory_order_release);
    cancelRender(false);
    if (process) { process->disconnect(this); process->waitForFinished(1000); }
    pool.clear(); pool.waitForDone();
    if (cache) cache->setProtectedThumbnails({},this);
}
void ThumbnailQueue::syncProtectedThumbnails() {
    if (!cache) return;
    QSet<QString> nextProtected;
    if (enabled) {
        nextProtected.reserve(visible.size());
        for (const auto& id:visible) {
            const auto it=indexById.constFind(id);
            if (it!=indexById.cend() && !states[*it].key.isEmpty())
                nextProtected.insert(states[*it].key);
        }
    }
    if (nextProtected==protectedKeys) return;
    protectedKeys=std::move(nextProtected);
    cache->setProtectedThumbnails(protectedKeys,this);
}
bool ThumbnailQueue::eligible(const QString& id) const {
    return enabled && indexById.contains(id) && !excluded.contains(id);
}
bool ThumbnailQueue::inFlight(const QString& key) const {
    if (process && renderKey==key) return true;
    for (const auto& job:decodes) if (job.key==key) return true;
    return false;
}
void ThumbnailQueue::setItemKey(int index,const QString& nextKey) {
    auto& st=states[index];
    if (st.key==nextKey) return;
    if (!st.key.isEmpty()) {
        if (auto it=indicesByKey.find(st.key);it!=indicesByKey.end()) {
            it->removeOne(index);
            if (it->isEmpty()) {
                // Prune superseded identities immediately once the last owner leaves.
                const QString stale=st.key;
                indicesByKey.erase(it);
                detailAttempts.remove(stale);
                failed.remove(stale);
                warmed.remove(stale);
            }
        }
    }
    st.key=nextKey;
    if (!nextKey.isEmpty()) indicesByKey[nextKey].append(index);
}
QString ThumbnailQueue::findJobOwner(const QString& key,const QString& preferredId,bool isRender,
    bool wasForeground,bool& outForeground) const {
    if (!enabled) return {};
    const auto it=indicesByKey.constFind(key);
    if (it==indicesByKey.cend()) return {};
    // Prefer an eligible visible owner (promoting a background job if it or an alias enters view).
    QString visibleMatch;
    for (int idx:*it) {
        const auto& id=items[idx].id;
        if (!excluded.contains(id) && visibleSet.contains(id)) {
            if (id==preferredId) { outForeground=true; return id; }
            if (visibleMatch.isEmpty()) visibleMatch=id;
        }
    }
    if (!visibleMatch.isEmpty()) { outForeground=true; return visibleMatch; }
    // A formerly visible content job moved offscreen cancels and retries after quiet.
    if (isRender && wasForeground) return {};
    if (!backgroundAllowed()) return {};
    QString backgroundMatch;
    for (int idx:*it) {
        const auto& id=items[idx].id;
        if (backgroundTarget(id)) {
            if (id==preferredId) { outForeground=false; return id; }
            if (backgroundMatch.isEmpty()) backgroundMatch=id;
        }
    }
    if (!backgroundMatch.isEmpty()) { outForeground=false; return backgroundMatch; }
    return {};
}
int ThumbnailQueue::pendingVisibleAlias(const QString& key,const QString& owner) const {
    if (!enabled || visibleSet.contains(owner)) return -1;
    const int previous=indexById.value(owner,-1);
    if (previous<0 || states[previous].key!=key) return -1;
    const auto& source=items[previous];
    for (const auto& id:visible) {
        const int idx=indexById.value(id,-1);
        if (idx<0 || excluded.contains(id)) continue;
        const auto& state=states[idx];
        if (state.hydrated && !state.dirty) continue;
        const auto& candidate=items[idx];
        if (candidate.path==source.path && candidate.kind==source.kind && candidate.bound()==source.bound())
            return idx;
    }
    return -1;
}
void ThumbnailQueue::reconcileInFlight() {
    for (auto& job:decodes) {
        if (job.cancelled->load(std::memory_order_relaxed)) continue;
        bool fg=false;
        const auto owner=findJobOwner(job.key,job.id,false,job.foreground,fg);
        if (owner.isEmpty() || (job.detailOnly && (!fg || !wantDetail))) job.cancelled->store(true,std::memory_order_release);
        else { job.id=owner; job.foreground=fg; }
    }
    if (process && !cancelled) {
        bool fg=false;
        const auto owner=findJobOwner(renderKey,renderId,true,renderForeground,fg);
        if (!owner.isEmpty()) { renderId=owner; renderForeground=fg; }
        // A preparation slice can yield between two aliases. Keep the child
        // until the visible candidate's full key is known, without doing I/O here.
        else if (!renderForeground || pendingVisibleAlias(renderKey,renderId)<0) cancelRender(false);
    }
}
QString ThumbnailQueue::resolveCompletionOwner(const QString& key,const QString& preferredId,bool isRender,
    QSize& outBound,bool& outForeground) {
    if (!enabled || !keyFor) return {};
    const auto it=indicesByKey.constFind(key);
    if (it==indicesByKey.cend()) return {};
    // Copy indices because stale-key dirtying doesn't mutate indicesByKey here,
    // while keyFor is an external callback.
    const auto indices=*it;
    QVarLengthArray<int,4> candidates;
    // Check preferred owner first, then visible aliases, then eligible background aliases.
    for (int idx:indices) {
        const auto& id=items[idx].id;
        if (id==preferredId && ((!excluded.contains(id) && visibleSet.contains(id)) || backgroundTarget(id)))
            candidates.append(idx);
    }
    for (int idx:indices) {
        const auto& id=items[idx].id;
        if (id!=preferredId && !excluded.contains(id) && visibleSet.contains(id))
            candidates.append(idx);
    }
    // The child can also finish before the next scheduled preparation slice.
    const int pending=isRender ? pendingVisibleAlias(key,preferredId) : -1;
    if (pending>=0 && !candidates.contains(pending)) candidates.append(pending);
    if (backgroundAllowed()) {
        for (int idx:indices) {
            const auto& id=items[idx].id;
            if (id!=preferredId && !visibleSet.contains(id) && backgroundTarget(id))
                candidates.append(idx);
        }
    }
    const uint64_t gen=stateGeneration;
    for (int idx:candidates) {
        if (idx>=items.size()) continue;
        const Item item=items[idx];
        const QString currentKey=keyFor(item.id);
        if (!enabled || stateGeneration!=gen) return {};
        if (currentKey==key) {
            if (idx==pending) {
                setItemKey(idx,key);
                syncProtectedThumbnails();
            }
            outBound=item.bound();
            outForeground=visibleSet.contains(item.id);
            return item.id;
        }
        // Source identity drifted without an intervening refresh(); mark dirty so
        // the next pass refreshes the key instead of retrying the stale key forever.
        states[size_t(idx)].dirty=true;
        states[size_t(idx)].hydrated=false;
        backDoneCursor={};
        backPrepCursor={};
    }
    return {};
}
void ThumbnailQueue::setItems(const QList<Item>& next) {
    if (items==next) return;
    // A speculative sweep larger than the disk partition evicts its own results
    // and restarts on every show. Estimate before fingerprinting distant sources.
    using Cache=preview::PreviewCache;
    constexpr int bytesPerTile=4*Cache::ThumbnailWidth*Cache::ThumbnailHeight+36+12; // APC1 and IMG1 headers
    constexpr auto capacity=std::min<int>(Cache::DiskEntries,Cache::DiskLimit/bytesPerTile);
    warmAll=next.size()<=capacity || std::count_if(next.cbegin(),next.cend(),[](const Item& item) {
        return !item.selectionThumbnail && isBackgroundSupportedKind(item.kind);
    })<=capacity;
    ++stateGeneration;
    if (next.size()==items.size() && indexById.size()==items.size()) {
        bool sameIds=true;
        for (int i=0;i<next.size();++i) if (items[i].id!=next[i].id) { sameIds=false; break; }
        if (sameIds) {
            for (int i=0;i<next.size();++i) {
                if (items[i]!=next[i]) {
                    setItemKey(i,{});
                    states[size_t(i)]={};
                }
            }
            items=next;
            frontOrderDirty=true;
            backBucketsDirty=true;
            reconcileInFlight();
            syncProtectedThumbnails();
            schedule();
            return;
        }
    }
    QHash<QString,int> nextIndexById; nextIndexById.reserve(next.size());
    for (int i=0;i<next.size();++i) nextIndexById.insert(next[i].id,i);
    std::vector<ItemState> nextStates(size_t(next.size()));
    QHash<QString,QVarLengthArray<int,2>> nextIndicesByKey;
    nextIndicesByKey.reserve(std::min<qsizetype>(indicesByKey.size(),next.size()));
    for (int i=0;i<next.size();++i) {
        if (nextIndexById.value(next[i].id,-1)!=i) continue;
        const auto oldIt=indexById.constFind(next[i].id);
        if (oldIt!=indexById.cend() && items[*oldIt]==next[i]) {
            nextStates[size_t(i)]=std::move(states[size_t(*oldIt)]);
            if (!nextStates[size_t(i)].key.isEmpty())
                nextIndicesByKey[nextStates[size_t(i)].key].append(i);
        }
    }
    items=next;
    states=std::move(nextStates);
    indexById=std::move(nextIndexById);
    indicesByKey=std::move(nextIndicesByKey);
    for (auto it=failed.begin();it!=failed.end();) {
        if (!indicesByKey.contains(*it)) it=failed.erase(it); else ++it;
    }
    for (auto it=warmed.begin();it!=warmed.end();) {
        if (!indicesByKey.contains(*it)) it=warmed.erase(it); else ++it;
    }
    frontOrderDirty=true;
    backBucketsDirty=true;
    reconcileInFlight();
    syncProtectedThumbnails();
    schedule();
}
void ThumbnailQueue::demand(QStringList front,QStringList next,QSet<QString> omit,bool active,bool background,bool detail) {
    // Up to 48 detail and base pairs fit the existing 16 MiB thumbnail budget.
    detail=detail && active && front.size()<=48;
    const bool navigation=detail!=wantDetail || visible!=front || nearby!=next || excluded!=omit || enabled!=active;
    const bool changedDemand=navigation || warm!=background;
    if (!changedDemand) return;
    ++stateGeneration;
    if (navigation) {
        backgroundSuppressed=false;
        detailAttempts.clear();
    }
    wantDetail=detail;
    const auto oldVisibleSet=std::move(visibleSet);
    const auto oldNearbySet=std::move(nearbySet);
    const auto oldExcluded=std::move(excluded);
    visible=std::move(front); nearby=std::move(next); excluded=std::move(omit); enabled=active; warm=background;
    visibleSet.clear(); visibleSet.reserve(visible.size());
    for (const auto& id:visible) visibleSet.insert(id);
    nearbySet.clear(); nearbySet.reserve(nearby.size());
    for (const auto& id:nearby) nearbySet.insert(id);
    quiet.restart();
    frontOrderDirty=true;
    backBucketsDirty=true;
    if (!enabled) {
        dispatch.stop();
        debouncePending=false;
        // Hidden RAM is cleared by the owner. A later show rehydrates disk.
        for (auto& st:states) { st.key.clear(); st.dirty=false; st.hydrated=false; }
        indicesByKey.clear(); failed.clear(); warmed.clear();
        reconcileInFlight();
    } else {
        // A key may have changed while its source was offscreen/unwatched.
        auto markDirty=[this](const QString& id) {
            const auto it=indexById.constFind(id);
            if (it!=indexById.cend()) { states[size_t(*it)].dirty=true; states[size_t(*it)].hydrated=false; }
        };
        for (const auto& id:visible) if (!oldVisibleSet.contains(id)) markDirty(id);
        for (const auto& id:nearby) if (!oldNearbySet.contains(id)) markDirty(id);
        for (const auto& id:oldExcluded) if (!excluded.contains(id)) markDirty(id);
        reconcileInFlight();
        schedule();
    }
    syncProtectedThumbnails();
    notify();
}
void ThumbnailQueue::refresh(bool reset) {
    ++stateGeneration;
    for (auto& st:states) { st.dirty=true; st.hydrated=false; }
    if (reset) {
        backgroundSuppressed=true;
        detailAttempts.clear();
        failed.clear(); warmed.clear();
        for (auto& job:decodes) job.cancelled->store(true,std::memory_order_release);
        cancelRender(false);
    }
    backDoneCursor={};
    backPrepCursor={};
    quiet.restart();
    schedule();
}
bool ThumbnailQueue::needsRecovery(const QString& id,const QString& key) const {
    if (!enabled || key.isEmpty() || !visibleSet.contains(id) || excluded.contains(id)) return false;
    if (dispatch.isActive() && (debouncePending || dispatch.remainingTime()<=1)) return false;
    const auto it=indexById.constFind(id);
    if (it==indexById.cend()) return false;
    const auto& st=states[size_t(*it)];
    return !st.dirty && st.hydrated && st.key==key && !inFlight(key) && !failed.contains(key);
}
void ThumbnailQueue::recoverVisible() {
    if (!enabled || !cache || !cache->allowsPreload()) return;
    if (dispatch.isActive() && (debouncePending || dispatch.remainingTime()<=1)) return;
    for (const auto& id:visible) {
        if (excluded.contains(id)) continue;
        const auto it=indexById.constFind(id);
        if (it==indexById.cend()) continue;
        const auto& st=states[size_t(*it)];
        if (!st.dirty && st.hydrated && !st.key.isEmpty() && cache->peekThumbnail(st.key).isNull() &&
            !inFlight(st.key) && !failed.contains(st.key)) {
            schedule(1,false);
            return;
        }
    }
}
void ThumbnailQueue::schedule(int delay,bool debounce) {
    if (!enabled) { dispatch.stop(); debouncePending=false; return; }
    // Only user/source debounces protect their quiet period. A background
    // deadline must never hold up a newly freed foreground worker slot.
    if (debounce || !dispatch.isActive() || (!debouncePending && delay<dispatch.remainingTime())) {
        debouncePending=debounce; dispatch.start(delay);
    }
}
void ThumbnailQueue::rebuildFrontOrder() {
    frontOrder.clear();
    frontOrder.reserve(size_t(visible.size()));
    QSet<int> seen; seen.reserve(visible.size());
    for (bool images:{true,false}) {
        for (const auto& id:visible) {
            if (excluded.contains(id)) continue;
            const auto it=indexById.constFind(id);
            if (it==indexById.cend()) continue;
            const int idx=*it;
            if (seen.contains(idx)) continue;
            if ((items[idx].kind=="image")==images) {
                seen.insert(idx);
                frontOrder.push_back(idx);
            }
        }
    }
    frontOrderDirty=false;
}
void ThumbnailQueue::rebuildBackBuckets() {
    for (auto& bucket:backBuckets) bucket.clear();
    backDoneCursor={};
    backPrepCursor={};
    std::vector<uint8_t> seen(states.size(),0);
    for (int idx:frontOrder) seen[size_t(idx)]=1;
    for (const auto& id:excluded) {
        const auto it=indexById.constFind(id);
        if (it!=indexById.cend()) seen[size_t(*it)]=1;
    }
    for (const auto& id:nearby) {
        const auto it=indexById.constFind(id);
        if (it==indexById.cend()) continue;
        const int idx=*it;
        if (seen[size_t(idx)]) continue;
        seen[size_t(idx)]=1;
        const auto& kind=items[idx].kind;
        if (!isBackgroundSupportedKind(kind)) continue;
        backBuckets[kind=="image"?0:1].push_back(idx);
    }
    backBucketsDirty=false;
    if (!warmAll) return;
    backBuckets[2].reserve(size_t(items.size()));
    for (int idx=0;idx<items.size();++idx) {
        if (seen[size_t(idx)]) continue;
        const auto& kind=items[idx].kind;
        if (!isBackgroundSupportedKind(kind)) continue;
        if (indexById.value(items[idx].id,-1)!=idx) continue;
        backBuckets[kind=="image"?2:3].push_back(idx);
    }
}
bool ThumbnailQueue::hasPendingBackground() const {
    for (size_t b=0;b<4;++b) {
        if (backDoneCursor[b]<backBuckets[b].size() || backPrepCursor[b]<backBuckets[b].size())
            return true;
    }
    return false;
}
bool ThumbnailQueue::hasAnyBackgroundCandidate() const {
    if (!warmAll) return !nearby.isEmpty();
    for (int idx=0;idx<items.size();++idx) {
        const auto& item=items[idx];
        if (!isBackgroundSupportedKind(item.kind)) continue;
        if (visibleSet.contains(item.id) || excluded.contains(item.id)) continue;
        if (indexById.value(item.id,-1)==idx) return true;
    }
    return false;
}
void ThumbnailQueue::work() {
    if (!enabled || !cache || !cache->allowsPreload()) return;
    const uint64_t gen=stateGeneration;
    if (frontOrderDirty) rebuildFrontOrder();

    QElapsedTimer slice; slice.start();
    int prepared=0;
    auto budgetExhausted=[&] { return prepared>=4 || (prepared>0 && slice.elapsed()>=8); };

    auto prepareItem=[&](int idx,bool front,bool isNearby,bool needsKey) -> bool {
        ++prepared;
        const Item item=items[idx];
        QString key=states[size_t(idx)].key;
        if (needsKey) {
            const QString old=key;
            key=keyFor?keyFor(item.id):QString();
            if (!enabled || stateGeneration!=gen) return false;
            setItemKey(idx,key);
            states[size_t(idx)].dirty=false;
            states[size_t(idx)].hydrated=true;
            if (front && !key.isEmpty() && !protectedKeys.contains(key)) syncProtectedThumbnails();
            if (key!=old || (process && renderForeground && !visibleSet.contains(renderId))) {
                reconcileInFlight();
                if (front && !old.isEmpty()) syncProtectedThumbnails();
            }
        } else if (front && !key.isEmpty() && !protectedKeys.contains(key)) {
            syncProtectedThumbnails();
        }
        // Hydrate before checking failures/decode: the RAM pool can have
        // evicted a successful output while a full image or pressure trim ran.
        // Distant background items beyond RAM capacity warm disk without
        // evicting visible or nearby thumbnails from RAM.
        const qint64 estimatedBytes=qint64(item.bound().width())*item.bound().height()*4;
        const bool retainInRam=front || isNearby || cache->hasThumbnailRoom(estimatedBytes);
        if (!key.isEmpty()) {
            if (front) {
                if (cache->thumbnail(key,item.bound()).isNull()) warmed.remove(key);
            } else if (retainInRam) {
                if (cache->peekThumbnail(key).isNull()) {
                    if (!cache->thumbnail(key,item.bound()).isNull()) warmed.insert(key);
                    else warmed.remove(key);
                } else {
                    warmed.insert(key);
                }
            } else if (cache->peekThumbnail(key).isNull() && !warmed.contains(key)) {
                if (cache->hasDiskThumbnail(key)) warmed.insert(key);
            }
        }
        if (changed) {
            changed(item.id,key);
            if (!enabled || stateGeneration!=gen) return false;
        }
        if (front && (item.kind=="model" || item.kind=="material") && sourcesChanged) {
            sourcesChanged();
            if (!enabled || stateGeneration!=gen) return false;
        }
        return true;
    };

    // Visible images first, then visible content. No queued worker backlog can
    // outrank a newly visible request. The two decode slots are independent of F3D.
    for (int idx:frontOrder) {
        const auto& st=states[size_t(idx)];
        const bool needsKey=st.dirty || !st.hydrated;
        // A known miss must not spend every preparation slice retrying disk
        // while its worker is busy. Still check for RAM publication below.
        const bool blocked=st.waitingForSlot && (items[idx].kind=="image"
            ? int(decodes.size())>=ImageWorkers : bool(process));
        const bool needsVisibleRecovery=!blocked && !needsKey && !st.key.isEmpty() &&
            cache->peekThumbnail(st.key).isNull() && !inFlight(st.key) && !failed.contains(st.key);
        if (needsKey || needsVisibleRecovery) {
            if (budgetExhausted()) { schedule(1,false); return; }
            if (!prepareItem(idx,true,false,needsKey)) return;
        }
        const QString key=states[size_t(idx)].key;
        states[size_t(idx)].waitingForSlot=false;
        if (key.isEmpty() || !cache->peekThumbnail(key).isNull() || inFlight(key) || failed.contains(key)) continue;
        const Item item=items[idx];
        if (item.kind=="image") {
            if (int(decodes.size())>=ImageWorkers) { states[size_t(idx)].waitingForSlot=true; continue; }
            decode(item,key,true);
            if (!enabled || stateGeneration!=gen) return;
        } else if (item.kind=="model" || item.kind=="material" || item.kind=="file" || item.kind=="video") {
            if (process) {
                states[size_t(idx)].waitingForSlot=true;
                if (!renderForeground && !cancelled) cancelRender(true);
                continue;
            }
            if (!render(item,key,true)) {
                if (enabled && stateGeneration==gen) failed.insert(key);
            }
            if (!enabled || stateGeneration!=gen) return;
        } else {
            failed.insert(key);
        }
    }

    // Nearby/remaining work follows only after a finite quiet period.
    if (!backgroundAllowed()) return;
    const qint64 quietMs=quiet.elapsed();
    if (quietMs<BackgroundDelay) {
        if (wantDetail || (backBucketsDirty?hasAnyBackgroundCandidate():hasPendingBackground()))
            schedule(std::max(1,BackgroundDelay-int(quietMs)),false);
        return;
    }
    // A warm disk hit paints immediately. Refine it once after scrolling stops,
    // using the same two worker slots and the same source identity checks.
    if (wantDetail) for (int idx:frontOrder) {
        if (int(decodes.size())>=ImageWorkers) break;
        const auto& item=items[idx];
        const auto& key=states[size_t(idx)].key;
        if (item.kind!="image" || key.isEmpty() || detailAttempts.contains(key) ||
            inFlight(key) || !cache->peekDetail(key).isNull()) continue;
        const auto base=cache->peekThumbnail(key);
        if (base.width()<preview::PreviewCache::ThumbnailWidth && base.height()<preview::PreviewCache::ThumbnailHeight) continue;
        decode(item,key,true,true);
        if (!enabled || stateGeneration!=gen) return;
    }
    if (backBucketsDirty) rebuildBackBuckets();

    auto isBackFinished=[&](int idx) -> bool {
        const auto& st=states[size_t(idx)];
        if (st.dirty || !st.hydrated) return false;
        if (st.key.isEmpty() || failed.contains(st.key) || warmed.contains(st.key)) return true;
        if (!cache->peekThumbnail(st.key).isNull()) {
            warmed.insert(st.key);
            return true;
        }
        return false;
    };

    for (size_t b=0;b<4;++b) {
        const auto& bucket=backBuckets[b];
        const bool isImageBucket=(b==0 || b==2);
        const bool isNearby=(b==0 || b==1);
        auto& doneCur=backDoneCursor[b];
        auto& prepCur=backPrepCursor[b];
        auto laneBusy=[&] {
            // Leave the second decode slot available for foreground arrivals during warming.
            return isImageBucket?(int(decodes.size())>=1):bool(process);
        };

        if (!laneBusy()) {
            bool prefixDone=true;
            for (size_t pos=doneCur;pos<bucket.size();++pos) {
                const int idx=bucket[pos];
                if (states[size_t(idx)].dirty || !states[size_t(idx)].hydrated) {
                    if (budgetExhausted()) { schedule(1,false); return; }
                    if (!prepareItem(idx,false,isNearby,true)) return;
                    if (pos>=prepCur) prepCur=pos+1;
                }
                if (isBackFinished(idx)) {
                    if (prefixDone) doneCur=pos+1;
                    continue;
                }
                const QString key=states[size_t(idx)].key;
                if (inFlight(key)) {
                    prefixDone=false;
                    continue;
                }
                const Item item=items[idx];
                if (isImageBucket) {
                    decode(item,key,false);
                    if (!enabled || stateGeneration!=gen) return;
                    prefixDone=false;
                    break;
                }
                if (!render(item,key,false)) {
                    if (!enabled || stateGeneration!=gen) return;
                    failed.insert(key);
                    if (prefixDone) doneCur=pos+1;
                    continue;
                }
                if (!enabled || stateGeneration!=gen) return;
                prefixDone=false;
                break;
            }
        }

        if (prepCur<bucket.size()) {
            if (prepCur<doneCur) prepCur=doneCur;
            while (prepCur<bucket.size()) {
                const int idx=bucket[prepCur];
                if (states[size_t(idx)].dirty || !states[size_t(idx)].hydrated) {
                    if (budgetExhausted()) { schedule(1,false); return; }
                    if (!prepareItem(idx,false,isNearby,true)) return;
                }
                if (doneCur==prepCur && isBackFinished(idx)) ++doneCur;
                ++prepCur;
            }
        }
    }
}
void ThumbnailQueue::notify() { if (activityChanged) activityChanged(); }
void ThumbnailQueue::publish(const QString& key,QSize bound,const QImage& image) {
    bool isVisible=false,isNearby=false;
    QStringList notifyIds;
    if (const auto it=indicesByKey.constFind(key);it!=indicesByKey.cend()) {
        notifyIds.reserve(it->size());
        for (int idx:*it) {
            const auto& id=items[idx].id;
            notifyIds.append(id);
            if (visibleSet.contains(id)) isVisible=true;
            else if (nearbySet.contains(id)) isNearby=true;
        }
    }
    if (isVisible && !protectedKeys.contains(key)) syncProtectedThumbnails();
    const bool retain=isVisible || isNearby || cache->hasThumbnailRoom(image.sizeInBytes());
    cache->putThumbnail(key,image,bound,retain);
    warmed.insert(key);
    // Only visible tiles are protected in RAM; nearby tiles rejected due to
    // protected_capacity are already valid on disk and tracked in warmed.
    if (isVisible && retain && cache->allowsPreload() && cache->peekThumbnail(key).isNull())
        failed.insert(key);
    if (changed) {
        for (const auto& id:notifyIds) {
            if (!changed) break;
            changed(id,key);
        }
    }
}
void ThumbnailQueue::decode(const Item& item,const QString& key,bool front,bool detailOnly) {
    const auto token=std::make_shared<std::atomic_bool>(false);
    const uint64_t serial=nextDecodeSerial++;
    const bool refine=front && wantDetail;
    if (refine) detailAttempts.insert(key);
    decodes.push_back({serial,item.id,key,front,detailOnly,token});
    peakImages=std::max(peakImages,int(decodes.size()));
    const auto source=preview::sourceFingerprint(item.path);
    const auto life=alive;
    const QSize bound=item.bound();
    const QString path=item.path;
    pool.start(QRunnable::create([this,life,serial,key,path,bound,source,token,refine,detailOnly] {
#ifdef _WIN32
        ::SetThreadPriority(::GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
        const int nice=10;
#elif defined(Q_OS_MACOS)
        // PRIO_PROCESS would also throttle the UI thread on macOS.
        ::pthread_set_qos_class_self_np(QOS_CLASS_BACKGROUND,0);
        const int nice=::getpriority(PRIO_PROCESS,0);
#else
        ::setpriority(PRIO_PROCESS,0,19);
#ifdef SYS_ioprio_set
        ::syscall(SYS_ioprio_set,1,0,3<<13);
#endif
        const int nice=::getpriority(PRIO_PROCESS,0);
#endif
        QElapsedTimer timer; timer.start();
        QImage image,detail;
        bool raced=false;
        if (!token->load(std::memory_order_acquire) && source.exists) {
            image=smallImage(path,refine?preview::PreviewCache::DetailSize:bound);
            if (refine && (image.width()>bound.width() || image.height()>bound.height())) {
                detail=image;
                if (!detailOnly) image=image.scaled(bound,Qt::KeepAspectRatio,Qt::SmoothTransformation);
            }
            const auto after=preview::sourceFingerprint(path);
            if (token->load(std::memory_order_acquire)) {
                image={};
            } else if (after!=source) {
                raced=true;
                image={};
            }
        }
        const auto elapsed=timer.nsecsElapsed()/1000;
        if (!life->load(std::memory_order_acquire)) return;
        QMetaObject::invokeMethod(this,[this,life,serial,key,token,raced,elapsed,nice,image=std::move(image),detailOnly,detail=std::move(detail)]() mutable {
            if (!life->load(std::memory_order_relaxed)) return;
            finishDecode(serial,key,token,raced,elapsed,nice,std::move(image),detailOnly,std::move(detail));
        },Qt::QueuedConnection);
    }));
    notify();
}
void ThumbnailQueue::finishDecode(uint64_t serial,const QString& key,const std::shared_ptr<std::atomic_bool>& token,
    bool raced,qint64 elapsed,int nice,QImage image,bool detailOnly,QImage detail) {
    QString ownerId;
    bool wasFront=false;
    for (auto it=decodes.begin();it!=decodes.end();++it) {
        if (it->serial==serial) {
            ownerId=std::move(it->id);
            wasFront=it->foreground;
            decodes.erase(it);
            break;
        }
    }
    const bool wasCancelled=token->load(std::memory_order_relaxed);
    QSize bound;
    bool actualFront=wasFront;
    QString validOwner;
    if (!wasCancelled && !raced)
        validOwner=resolveCompletionOwner(key,ownerId,false,bound,actualFront);
    const bool valid=!wasCancelled && !raced && !image.isNull() && !validOwner.isEmpty();
    if (valid && !detailOnly) {
        failed.remove(key);
        ++decoded;
    } else if (!detailOnly && !wasCancelled && !raced && image.isNull() && !validOwner.isEmpty()) {
        failed.insert(key);
    }
    if (cache) {
        cache->observe("thumbnail",valid?(detailOnly?"refined":"generated"):image.isNull()?"skipped":"discarded",key,image.sizeInBytes(),
            valid?(actualFront?"visible":"background_image"):wasCancelled?"cancelled":"bounded_or_replaced",elapsed,{{"nice",nice}});
    }
    if (valid && !detailOnly) publish(key,bound,image);
    if (valid && !detail.isNull() && actualFront && wantDetail && protectedKeys.contains(key)) {
        cache->putDetail(key,std::move(detail));
        if (!cache->peekDetail(key).isNull()) {
            ++refined;
            const auto aliases=indicesByKey.value(key);
            const auto gen=stateGeneration;
            for (const int idx:aliases) {
                if (!changed || gen!=stateGeneration) break;
                const auto id=items[idx].id;
                if (visibleSet.contains(id)) changed(id,key);
            }
        }
    }
    notify();
    schedule(valid?1:25,false);
}
bool ThumbnailQueue::render(const Item& item,const QString& key,bool front) {
#ifdef ASSET_PREVIEW_CORE_ONLY
    if (item.kind!="file") return false;
#endif
    const auto config=configFor?configFor(item.id):QJsonObject{};
    const QFileInfo source(item.path); const auto request=QJsonDocument(config).toJson(QJsonDocument::Compact);
    const qint64 sourceLimit=item.kind=="video"?qint64(8)*1024*1024*1024:item.kind=="file"?2*1024*1024:256*1024*1024;
    if (config.isEmpty() || root.isEmpty() || !source.isFile() || source.size()>sourceLimit || request.size()>64*1024) return false;
    directory=std::make_unique<QTemporaryDir>(root+"/job-XXXXXX");
    if (!directory->isValid()) { directory.reset(); return false; }
    QFile input(directory->filePath("request.json"));
    if (!input.open(QIODevice::WriteOnly) || input.write(request)!=request.size()) { directory.reset(); return false; }
    input.close();
    cancelled=timedOut=renderPreempted=false;
    renderId=item.id; renderKey=key; renderForeground=front;
    auto* child=new QProcess(this);
#ifdef _WIN32
    if (!preview::WindowsJob::bind(*child)) {
        delete child;
        directory.reset();
        return false;
    }
#else
    child->setChildProcessModifier([owner=::getpid()] {
        if (::setsid()<0) _exit(126);
#ifdef __linux__
        if (::prctl(PR_SET_PDEATHSIG,SIGKILL)<0) _exit(126);
#endif
        if (::getppid()!=owner) _exit(126);
    });
#endif
    process=child;
    auto environment=QProcessEnvironment::systemEnvironment();
    environment.insert("TMPDIR",directory->path());
#ifdef _WIN32
    environment.insert("TEMP",directory->path());
    environment.insert("TMP",directory->path());
#endif
    child->setProcessEnvironment(environment); child->setStandardOutputFile(QProcess::nullDevice()); child->setStandardErrorFile(QProcess::nullDevice());
    auto elapsed=std::make_shared<QElapsedTimer>(); elapsed->start();
    const QString kind=item.kind;
    const QSize requestedBound=item.bound();
    auto finish=[this,child,key,kind,requestedBound,elapsed](bool success) {
        if (process!=child) return;
        deadline.stop();
        QFile receipt(directory->filePath("result.json")); QJsonObject details;
        if (receipt.open(QIODevice::ReadOnly) && receipt.size()<=4096) details=QJsonDocument::fromJson(receipt.readAll()).object();
        QImage image; const auto path=directory->filePath("thumbnail.png");
        if (success && QFileInfo(path).size()<=preview::PreviewCache::DiskItemLimit) image=smallImage(path,requestedBound);
        const bool wasCancelled=cancelled;
        const bool wasTimedOut=timedOut;
        const bool wasPreempted=renderPreempted;
        const bool wasFront=renderForeground;
        const QString ownerId=renderId;
        // Release child process and scratch ownership before invoking external callbacks.
        process.clear(); directory.reset(); renderId.clear(); renderKey.clear();
        renderForeground=false; cancelled=false; timedOut=false; renderPreempted=false;
        child->deleteLater();

        QSize bound=requestedBound;
        bool actualFront=wasFront;
        QString validOwner;
        if (!wasCancelled) validOwner=resolveCompletionOwner(key,ownerId,true,bound,actualFront);
        const bool valid=!wasCancelled && !image.isNull() && !validOwner.isEmpty();
        if (valid) {
            failed.remove(key);
            ++rendered;
        } else if ((wasTimedOut && indicesByKey.contains(key)) || (!wasCancelled && image.isNull() && !validOwner.isEmpty())) {
            failed.insert(key);
        }
        if (!details["renderer"].toString().isEmpty()) lastRenderer=details["renderer"].toString();
        lastError=details["error"].toString();
        if (!success && !wasCancelled && lastError.isEmpty()) lastError="Thumbnail worker failed";
        if (wasTimedOut) lastError="Thumbnail timed out";
        const auto category=kind=="file" || kind=="video"?kind:QStringLiteral("model");
        if (cache) {
            cache->observe("thumbnail",valid?"generated":image.isNull()?"skipped":"discarded",key,image.sizeInBytes(),
                valid?(actualFront?"visible_":"background_")+category:wasTimedOut?"timeout":wasCancelled?"cancelled":"bounded_or_failed",
                elapsed->nsecsElapsed()/1000,details);
        }
        if (valid) publish(key,bound,image);
        notify();
        if (sourcesChanged) sourcesChanged();
        schedule((valid || wasPreempted)?1:25,false);
    };
    connect(child,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[finish](int code,QProcess::ExitStatus status) { finish(code==0 && status==QProcess::NormalExit); });
    connect(child,&QProcess::errorOccurred,this,[finish](QProcess::ProcessError error) { if (error==QProcess::FailedToStart) finish(false); });
    deadline.start(30000);
    child->start(QCoreApplication::applicationFilePath(),{"--thumbnail-job",directory->path()});
    if (process==child) {
        notify();
        if (sourcesChanged) sourcesChanged();
    }
    return true;
}
void ThumbnailQueue::cancelRender(bool preempted) {
    if (!process) return;
    if (preempted) renderPreempted=true;
    if (cancelled) return;
    cancelled=true; deadline.stop();
#ifndef _WIN32
    const auto pid=process->processId(); if (pid>0) ::kill(-pid,SIGKILL);
#endif
    process->kill();
}
QSet<QString> ThumbnailQueue::loadingIds() const {
    QSet<QString> ids;
    auto addAliases=[&](const QString& ownerId,const QString& key) {
        ids.insert(ownerId);
        if (const auto it=indicesByKey.constFind(key);it!=indicesByKey.cend()) {
            for (int idx:*it) {
                const auto& id=items[idx].id;
                if (eligible(id)) ids.insert(id);
            }
        }
    };
    for (const auto& job:decodes)
        if (!job.detailOnly && !job.cancelled->load(std::memory_order_relaxed)) addAliases(job.id,job.key);
    if (process && !cancelled) addAliases(renderId,renderKey);
    return ids;
}
QStringList ThumbnailQueue::workingIds() const {
    QStringList ids;
    ids.reserve(int(decodes.size())+(process?1:0));
    for (const auto& job:decodes) ids.append(job.id);
    if (process) ids.append(renderId);
    return ids;
}
QJsonObject ThumbnailQueue::metrics() const {
    QJsonArray images;
    for (const auto& job:decodes)
        images.append(QJsonObject{{"id",job.id},{"foreground",job.foreground},{"cancelled",job.cancelled->load(std::memory_order_relaxed)}});
    bool ready=true;
    if (enabled) {
        for (const auto& id:visible) {
            if (excluded.contains(id)) continue;
            const auto it=indexById.constFind(id);
            if (it==indexById.cend()) continue;
            const auto& st=states[size_t(*it)];
            if (st.dirty || !st.hydrated ||
                (!st.key.isEmpty() && (!cache || cache->peekThumbnail(st.key).isNull()) && (!failed.contains(st.key) || inFlight(st.key)))) {
                ready=false; break;
            }
        }
    }
    return {{"worker_active",!decodes.empty() || bool(process) || dispatch.isActive()},{"worker_limit",3},
        {"visible_ready",ready},{"foreground_active",enabled && !ready},
        {"image_worker_limit",ImageWorkers},{"image_workers",images},{"image_peak",peakImages},{"render_worker_limit",1},
        {"worker_id",renderId},{"worker_pid",process?double(process->processId()):0},{"worker_nice",19},
        {"rendered",rendered},{"decoded",decoded},{"refined",refined},{"renderer",lastRenderer},{"render_error",lastError},
        {"warming",warm && !backgroundSuppressed},{"enabled",enabled},{"targets",items.size()},{"thumbnail_width",256},{"thumbnail_height",160}};
}
