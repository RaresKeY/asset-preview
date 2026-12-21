#pragma once
#include "preview_cache.h"
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QVarLengthArray>
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>
class QProcess;
class QTemporaryDir;

// One window-owned scheduler, shared by Overview and ordinary project layouts.
// All identities/cache publications stay on the GUI thread; decodes are frozen
// requests and content jobs retain their independent hard-cancellation boundary.
class ThumbnailQueue final : public QObject {
public:
    struct Item {
        QString id,path,kind;
        bool selectionThumbnail=false;
        bool operator==(const Item&) const = default;
        QSize bound() const {
            return selectionThumbnail?preview::PreviewCache::SelectionThumbnailSize:
                QSize(preview::PreviewCache::ThumbnailWidth,preview::PreviewCache::ThumbnailHeight);
        }
    };
    ThumbnailQueue(preview::PreviewCache*,QString directory,QObject* parent=nullptr);
    ~ThumbnailQueue() override;
    void setItems(const QList<Item>&);
    void demand(QStringList visible,QStringList nearby,QSet<QString> excluded,bool enabled,bool warm,bool detail=false);
    void refresh(bool reset=false);
    bool needsRecovery(const QString& id,const QString& key) const;
    void recoverVisible();
    QSet<QString> loadingIds() const;
    QStringList workingIds() const;
    QJsonObject metrics() const;
    bool warmsAllItems() const { return warmAll; }
    bool backgroundAllowed() const { return enabled && warm && !backgroundSuppressed; }
    std::function<QString(const QString&)> keyFor;
    std::function<QJsonObject(const QString&)> configFor;
    std::function<void(const QString&,const QString&)> changed;
    std::function<void()> activityChanged;
    std::function<void()> sourcesChanged;
private:
    struct ItemState {
        QString key;
        bool dirty=true;
        bool hydrated=false;
        bool waitingForSlot=false;
    };
    struct Decode {
        uint64_t serial=0;
        QString id,key;
        bool foreground=false,detailOnly=false;
        std::shared_ptr<std::atomic_bool> cancelled;
    };
    void schedule(int delay=25,bool debounce=true);
    void work();
    void decode(const Item&,const QString&,bool,bool detailOnly=false);
    void finishDecode(uint64_t serial,const QString& key,const std::shared_ptr<std::atomic_bool>& token,
        bool raced,qint64 elapsed,int nice,QImage image,bool detailOnly,QImage detail);
    bool render(const Item&,const QString&,bool);
    void cancelRender(bool preempted=false);
    void publish(const QString& key,QSize bound,const QImage& image);
    void syncProtectedThumbnails();
    void notify();
    void setItemKey(int index,const QString& nextKey);
    QString findJobOwner(const QString& key,const QString& preferredId,bool isRender,bool wasForeground,bool& outForeground) const;
    void reconcileInFlight();
    int pendingVisibleAlias(const QString& key,const QString& owner) const;
    QString resolveCompletionOwner(const QString& key,const QString& preferredId,bool isRender,
        QSize& outBound,bool& outForeground);
    void rebuildFrontOrder();
    void rebuildBackBuckets();
    bool hasPendingBackground() const;
    bool hasAnyBackgroundCandidate() const;
    bool eligible(const QString&) const;
    bool backgroundTarget(const QString& id) const {
        return backgroundAllowed() && !excluded.contains(id) && (warmAll || nearbySet.contains(id));
    }
    bool inFlight(const QString&) const;
    preview::PreviewCache* cache;
    QString root;
    QList<Item> items;
    std::vector<ItemState> states;
    QHash<QString,int> indexById;
    QHash<QString,QVarLengthArray<int,2>> indicesByKey;
    QStringList visible,nearby;
    QSet<QString> detailAttempts;
    bool wantDetail=false;
    QSet<QString> visibleSet,nearbySet,excluded,failed,warmed,protectedKeys;
    std::vector<int> frontOrder;
    std::array<std::vector<int>,4> backBuckets;
    std::array<size_t,4> backDoneCursor{},backPrepCursor{};
    bool frontOrderDirty=true,backBucketsDirty=true;
    std::vector<Decode> decodes;
    uint64_t nextDecodeSerial=1,stateGeneration=0;
    std::shared_ptr<std::atomic_bool> alive;
    QThreadPool pool;
    QTimer dispatch,deadline;
    QElapsedTimer quiet;
    bool debouncePending=false;
    bool enabled=false,warm=false,warmAll=true,backgroundSuppressed=false;
    bool renderForeground=false,cancelled=false,timedOut=false,renderPreempted=false;
    QPointer<QProcess> process;
    std::unique_ptr<QTemporaryDir> directory;
    QString renderId,renderKey,lastRenderer,lastError;
    int rendered=0,decoded=0,peakImages=0,refined=0;
};
