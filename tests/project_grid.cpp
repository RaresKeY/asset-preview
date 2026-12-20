#include "project_grid.h"
#include <QApplication>
#include <QComboBox>
#include <QCursor>
#include <QEvent>
#include <QHash>
#include <QJsonObject>
#include <QLabel>
#include <QPointer>
#include <QScrollBar>
#include <QVBoxLayout>
#include <iostream>
#include <stdexcept>

static void require(bool value,const char* message) { if(!value)throw std::runtime_error(message); }
class Card final : public QWidget {
public:
    using QWidget::QWidget;
    int parentChanges=0;
protected:
    bool event(QEvent* event) override {
        if(event->type()==QEvent::ParentChange)++parentChanges;
        return QWidget::event(event);
    }
};
struct LayoutCounter final : public QObject {
    int layoutRequests=0,moves=0,resizes=0;
    bool eventFilter(QObject* object,QEvent* event) override {
        switch(event->type()) {
            case QEvent::LayoutRequest: ++layoutRequests; break;
            case QEvent::Move: ++moves; break;
            case QEvent::Resize: ++resizes; break;
            default: break;
        }
        return QObject::eventFilter(object,event);
    }
    void reset() { layoutRequests=moves=resizes=0; }
};
static void installRecursive(QObject* root,QObject* filter) {
    root->installEventFilter(filter);
    for(auto* child:root->children()) installRecursive(child,filter);
}
static QJsonArray project(const QString& current) {
    return {QJsonObject{{"id","project"},{"label","Project"},{"current",current},
        {"entries",QJsonArray{QJsonObject{{"id","first"},{"label","First"}},
                              QJsonObject{{"id","second"},{"label","Second"}}}}}};
}
static QJsonArray manyProjects(int count,const QString& firstLabel="Very Long Project Workspace Title Zero For Elision") {
    QJsonArray list;
    for(int i=0;i<count;++i) {
        const QString id=QString("p%1").arg(i);
        const QString label=(i==0)?firstLabel:QString("Very Long Project Workspace Title %1").arg(i);
        list.append(QJsonObject{{"id",id},{"label",label},{"current",id+"-a"},
            {"entries",QJsonArray{QJsonObject{{"id",id+"-a"},{"label","Alpha"}},
                                  QJsonObject{{"id",id+"-b"},{"label","Beta"}}}}});
    }
    return list;
}
int main(int argc,char** argv) {
    QApplication app(argc,argv);
    try {
        QWidget host; QVBoxLayout layout(&host); ProjectGrid grid;
        layout.addWidget(&grid); host.resize(640,480); host.show();
        grid.setProjects(project("first"),2); QApplication::processEvents();
        QPointer<QWidget> pane=grid.cardParent("first");
        require(bool(pane),"Project has no card parent");
        QPointer<Card> first=new Card(pane); first->setMinimumSize(100,100);
        grid.attach("first",first); QApplication::processEvents();
        require(first->isVisible(),"Initial card is hidden");
        const int initialChanges=first->parentChanges;

        grid.setProjects(project("second"),2); QApplication::processEvents();
        require(first && first->isHidden(),"Changing current destroyed or displayed the departing card");
        require(first->parentWidget()==pane && first->parentChanges==initialChanges,
                "A member switch unnecessarily reparented the departing card");
        require(grid.describe(&host)["panes"].toArray().first().toObject()["loading"].toBool(),
                "Unadmitted replacement has no loading placeholder");
        delete first.data();
        QPointer<Card> second=new Card(grid.cardParent("second")); second->setMinimumSize(100,100);
        grid.attach("second",second); QApplication::processEvents();
        require(second->isVisible() && !grid.describe(&host)["panes"].toArray().first().toObject()["loading"].toBool(),
                "Replacement card did not publish visibly");

        // Removing a pane must hand its card back before QObject child teardown.
        grid.setProjects({},2); QApplication::processEvents();
        require(!pane && second && second->isHidden(),"Pane removal destroyed a service-owned card");
        require(second->parentWidget()==&host,"Removed pane retained the card parent");
        grid.setProjects(project("second"),2); grid.attach("second",second); QApplication::processEvents();
        require(second->isVisible() && second->parentWidget()==grid.cardParent("second"),
                "Detached card could not reenter a new pane");
        for(bool native:{false,true}) {
            if(native)grid.viewport()->setAttribute(Qt::WA_NativeWindow);
            QApplication::processEvents();
            const auto panes=grid.describe(&host)["panes"].toArray();
            const auto bounds=panes.first().toObject();
            QCursor::setPos(host.mapToGlobal(QPoint{bounds["x"].toInt()+30,bounds["y"].toInt()+100}));
            require(grid.adjacentHovered(-1)=="first","Pointer inside the pane did not target its previous member");
            QCursor::setPos(host.mapToGlobal(QPoint{1,1}));
            require(grid.adjacentHovered(-1).isEmpty(),"Pointer outside the viewport targeted a project");
        }
        grid.setProjects({},2); QApplication::processEvents();
        delete second.data();

        // Steady-state updates must avoid redundant grid relayout and preserve UI/focus.
        const auto many=manyProjects(12);
        grid.setProjects(many,2); QApplication::processEvents();
        QHash<QString,QPointer<Card>> cards;
        for(const auto& id:grid.visibleIds()) {
            auto* card=new Card(grid.cardParent(id)); card->setMinimumSize(80,80);
            cards.insert(id,card); grid.attach(id,card);
        }
        QApplication::processEvents();
        QWidget* pane0=grid.cardParent("p0-a");
        QWidget* pane1=grid.cardParent("p1-a");
        require(pane0 && pane1,"Multi-project panes were not created");
        auto* combo0=pane0->findChild<QComboBox*>();
        require(combo0,"Project pane has no member chooser");
        QLabel* label0=nullptr;
        for(auto* label:pane0->findChildren<QLabel*>())
            if(label->property("fullLabel").isValid()) { label0=label; break; }
        require(label0,"Project pane has no title label");
        combo0->setFocus(); QApplication::processEvents();
        require(host.focusWidget()==combo0,"Chooser did not accept focus");

        // Deliver the content layout request posted by the initial pane
        // attachments before counting work caused by subsequent publications.
        QCoreApplication::sendPostedEvents(grid.widget(),QEvent::LayoutRequest);
        const auto beforeDescribe=grid.describe(&host);
        const auto beforeLabelText=label0->text();
        LayoutCounter allCounter; installRecursive(grid.widget(),&allCounter);
        LayoutCounter untouchedCounter; installRecursive(pane1,&untouchedCounter);
        allCounter.reset(); untouchedCounter.reset();
        for(int i=0;i<5;++i) {
            grid.setProjects(many,2);
            for(const auto& id:grid.visibleIds())
                if(auto card=cards.value(id)) grid.attach(id,card);
            QApplication::processEvents();
        }
        require(allCounter.layoutRequests==0 && allCounter.moves==0 && allCounter.resizes==0,
                "Unchanged setProjects/attach triggered redundant grid layout work");
        require(grid.describe(&host)==beforeDescribe,"Steady-state update altered pane geometry");
        require(label0->text()==beforeLabelText,"Steady-state update altered elided label text");
        require(host.focusWidget()==combo0,"Steady-state update disrupted chooser focus");

        // Renaming one project updates only its label without relayouting untouched panes.
        const QString renamedTitle="Renamed Workspace With Extra Descriptive Characters For Elision";
        const auto renamed=manyProjects(12,renamedTitle);
        untouchedCounter.reset();
        grid.setProjects(renamed,2); QApplication::processEvents();
        require(label0->property("fullLabel").toString()==renamedTitle,"Renamed project fullLabel did not update");
        require(label0->text()==label0->fontMetrics().elidedText(renamedTitle,Qt::ElideRight,label0->width()),
                "Renamed project label was not re-elided cleanly");
        require(untouchedCounter.layoutRequests==0 && untouchedCounter.moves==0 && untouchedCounter.resizes==0,
                "Renaming one project relayouted untouched panes");
        require(host.focusWidget()==combo0,"Single-pane rename disrupted chooser focus");

        // Failed-save rollback snaps a diverged chooser selection back to authoritative current.
        combo0->setCurrentIndex(1);
        require(combo0->currentData().toString()=="p0-b","Test setup did not alter chooser selection");
        grid.setProjects(renamed,2); QApplication::processEvents();
        require(combo0->currentData().toString()=="p0-a" && combo0->toolTip()==combo0->currentText(),
                "setProjects did not restore chooser after a diverged selection");

        // Same-visibility scrolling and resizing suppress redundant viewportChanged notifications;
        // visibility transitions (scroll across rows, hide/show) still reconcile ownership.
        int viewportCallbacks=0;
        grid.viewportChanged=[&] { ++viewportCallbacks; };
        require(grid.verticalScrollBar()->maximum()>40,"Multi-project grid is not scrollable");
        grid.verticalScrollBar()->setValue(20); QApplication::processEvents();
        viewportCallbacks=0;
        const auto midVisible=grid.visibleIds();
        grid.verticalScrollBar()->setValue(30); QApplication::processEvents();
        require(grid.visibleIds()==midVisible,"Small scroll test crossed a row boundary unexpectedly");
        require(viewportCallbacks==0,"Same-visibility scroll fired redundant viewportChanged");

        grid.verticalScrollBar()->setValue(grid.verticalScrollBar()->maximum()); QApplication::processEvents();
        require(viewportCallbacks==1,"Visibility-changing scroll did not fire viewportChanged");
        require(grid.visibleIds()!=midVisible,"Scrolling to bottom did not change visibleIds");
        const auto bottomPanes=grid.describe(&host)["panes"].toArray();
        require(bottomPanes.last().toObject()["loading"].toBool(),
                "Unadmitted pane scrolled into view did not start loading indicator");
        require(!bottomPanes.first().toObject()["loading"].toBool(),
                "Scrolled-off pane kept loading indicator active");

        // Resizing without changing visibleIds updates pane geometry/elision without redundant viewportChanged.
        grid.verticalScrollBar()->setValue(0); QApplication::processEvents();
        grid.setProjects(renamed,2); QApplication::processEvents();
        viewportCallbacks=0;
        const int oldPaneWidth=pane0->width();
        const auto topVisible=grid.visibleIds();
        host.resize(670,480); QApplication::processEvents();
        require(grid.visibleIds()==topVisible,"Small width resize changed visibleIds unexpectedly");
        require(pane0->width()!=oldPaneWidth,"Width resize did not update pane geometry");
        require(label0->text()==label0->fontMetrics().elidedText(renamedTitle,Qt::ElideRight,label0->width()),
                "Width resize did not re-elide project label");
        require(viewportCallbacks==0,"Same-visibility resize fired redundant viewportChanged");

        // Density/order changes still reflow columns and ordering when viewport fits 3x220px panes.
        host.resize(740,480); QApplication::processEvents();
        QJsonArray reordered;
        for(int i=renamed.size()-1;i>=0;--i) reordered.append(renamed[i]);
        grid.setProjects(reordered,3); QApplication::processEvents();
        const auto denseState=grid.describe(&host);
        require(denseState["columns"].toInt()==3,"Density change did not reflow columns");
        require(denseState["panes"].toArray().first().toObject()["project"].toString()=="p11",
                "Reordered projects did not reflow into new order");

        // Hide clears loading indicators and forces visibility reconciliation on subsequent show.
        viewportCallbacks=0;
        host.hide(); QApplication::processEvents();
        for(const auto& value:grid.describe(&host)["panes"].toArray())
            require(!value.toObject()["loading"].toBool(),"Hidden grid retained active loading indicator");
        host.show(); QApplication::processEvents();
        require(viewportCallbacks>=1,"Showing a previously hidden grid did not trigger viewportChanged");

        grid.setProjects({},2); QApplication::processEvents();
        for(auto& card:cards) delete card.data();
        std::cout<<"Project member retirement, pane ownership, layout stability and reentry checks passed\n";
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
