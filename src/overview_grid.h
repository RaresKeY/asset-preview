#pragma once
#include "preview_cache.h"
#include "library_source.h"
#include <QAbstractScrollArea>
#include <QElapsedTimer>
#include <QHash>
#include <QSet>
#include <QTimer>
#include <functional>
#include <memory>
#include <utility>
class ThumbnailQueue;
class QToolButton;

class OverviewGrid final : public QAbstractScrollArea {
public:
    struct Item {
        QString id,label,path,kind,project,projectLabel,parent={},parentLabel={};
        bool viewed=false;
        int bundleSize=0;
        bool operator==(const Item&) const = default;
    };
    OverviewGrid(preview::PreviewCache*,const QString& jobDirectory,QWidget* parent=nullptr,bool selectionOnly=false);
    ~OverviewGrid() override;
    void setItems(QList<Item>,const QString& selected,bool grouped=false,bool onlyUnviewed=false,bool onlyIncoming=false,bool bundleHome=false);
    void setSearchText(const QString&,const QString& selected);
    QStringList itemIds() const;
    QImage cachedThumbnail(const QString& id) const {
        return cache?cache->peekThumbnail(keys.value(id)):QImage();
    }
    bool searching() const { return !searchPhrase.isEmpty(); }
    int itemCount() const { return items.size(); }
    QString firstId() const { return items.isEmpty()?QString():items.first().id; }
    void select(const QString&,bool reveal=false);
    void moveSelection(int delta);
    void setMarked(const QSet<QString>& ids);
    void setCompact(bool);
    void setThumbnailStep(int);
    QStringList visibleIds() const;
    QJsonObject describe(QWidget* window) const;
    void invalidate();
    void refresh();
    void warmItems(const QList<preview::LibrarySource>&,QStringList nearby,QSet<QString> active,bool ready,bool enabled,QStringList inlineModels={});
    QStringList workingIds() const;
    bool backgroundAllowed() const;
    QString selectedId() const { return current; }
    void selectionDemand(QStringList ids,bool open);
    QToolButton* emptyAction;
    std::function<QString(const QString&)> keyFor;
    std::function<QJsonObject(const QString&)> configFor;
    std::function<void(const QString&)> activated,selected;
    std::function<void(const QString&)> galleryRequested,closeGroupRequested;
    std::function<void(const QString&,const QPoint&)> organizeRequested;
    std::function<void(const QString&,const QPoint&)> fileMenuRequested;
    std::function<void(const QString&,Qt::KeyboardModifiers)> marked;
    std::function<void()> viewportChanged;
    std::function<void(const QString&)> thumbnailChanged;
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void scrollContentsBy(int dx,int dy) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void changeEvent(QEvent*) override;
    bool viewportEvent(QEvent*) override;
private:
    int columns() const;
    QRect tile(int index) const;
    QRect paintArea(int index) const;
    QRectF spinnerRect(int index) const;
    QRect checkbox(int index) const;
    std::pair<int,int> visibleTileRange(const QRect& area,int margin=0) const;
    std::pair<int,int> visibleHeadingRange(const QRect& area) const;
    int tileAt(QPoint position) const;
    int headingAt(QPoint position) const;
    void rebuildItemIndex();
    void invalidateTextCache();
    struct ScrollAnchor { QString id; int top=0; };
    ScrollAnchor scrollAnchor(const QSet<QString>& surviving={}) const;
    void reflow(const ScrollAnchor&);
    void layoutEmptyAction();
    void syncHeadingButtons(const QHash<QString,int>* preservedSlots=nullptr);
    void pruneKeys(bool forceSync=false);
    void syncProtectedThumbnails();
    void updateTile(const QString&);
    void updateHover(QPoint);
    void syncDemand();
    void thumbnailState();
    void applyItems(const QString& selected,bool groups);
    preview::PreviewCache* cache;
    QList<Item> allItems,items;
    QHash<QString,int> itemIndex;
    QString searchPhrase;
    QString current;
    bool bundleHome=false,bundled=false,projectCards=false;
    bool grouped=false,compact=false,unviewedOnly=false,incomingOnly=false;
    bool selectionOnly=false,selectionOpen=false;
    QStringList selectionIds;
    QList<QRect> tiles;
    struct Row { int start=0,end=0,top=0,bottom=0; };
    QList<Row> rows;
    struct Heading { QString id,label; QRect rect; bool nested=false; int buttonSlot=-1; };
    QList<Heading> headings;
    struct HeadingButtonSlot {
        QToolButton* gallery=nullptr;
        QToolButton* close=nullptr;
        QString headingId,label;
        int galleryWidth=-1;
        bool inUse=false;
    };
    QList<HeadingButtonSlot> headingButtonPool;
    QList<int> activeHeadingIndices;
    struct TileTextCache { QString title,subtitle; int titleWidth=-1,subtitleWidth=-1; };
    mutable QHash<int,TileTextCache> tileTextCache;
    mutable QHash<int,QPair<int,QString>> headingTextCache;
    int layoutColumns=1;
    int thumbnailStep=3;
    bool reflowing=false;
    bool thumbnailStateNotified=false;
    QSet<QString> checked;
    int hover=-1;
    QPoint hoverPosition{-1,-1};
    QHash<QString,QString> keys;
    QTimer spinner;
    QElapsedTimer spinClock;
    QSet<QString> loading;
    ThumbnailQueue* queue;
    bool hasWarmItems=false,warmReady=false,warmEnabled=false,recoveryScheduled=false;
    QStringList nearby,inlineModels;
    QList<preview::LibrarySource> warmSources;
    QSet<QString> active;
};
