#include "chrome.h"
#include "incoming_previews.h"
#include "preview_row.h"
#include "popup.h"
#include "overview_grid.h"
#include "service.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QDialog>
#include <QPushButton>
#include <QTextDocument>
#include <QSettings>
#include <QScrollBar>
#include <QStyle>
#include <QToolButton>
#ifdef __linux__
#include <sys/socket.h>
#endif

namespace {
constexpr int MaxNotices=64;
void addNotice(QJsonArray& next,const QJsonObject& target) {
    if(!next.isEmpty() && next.first()==target)return;
    for(auto i=next.size();i-->0;)if(next[i]==target)next.removeAt(i);
    next.prepend(target);
    if(next.size()>MaxNotices)next.removeLast();
}
}

bool incomingAgentRequest(QLocalSocket* socket,const QJsonObject& request) {
    const auto method=request["method"].toString();
    if(method=="ping" || method=="list")return false;
    if(request["agent"].toBool() || request.contains("codex") || request.contains("agy") ||
       (method=="add" && (request["entry"].toObject().contains("codex") || request["entry"].toObject().contains("agy"))))return true;
#ifdef __linux__
    // Older tools can use the local socket directly without the CLI's caller marker.
    ucred peer{}; socklen_t size=sizeof(peer);
    if(getsockopt(socket->socketDescriptor(),SOL_SOCKET,SO_PEERCRED,&peer,&size)==0) {
        QFile environment(QString("/proc/%1/environ").arg(peer.pid));
        if(environment.open(QIODevice::ReadOnly)) {
            const auto variables=environment.read(1024*1024).split('\0');
            for(const auto& variable:variables) {
                if(variable=="ASSET_PREVIEW_AGENT=1" || variable=="CLAUDECODE=1" ||
                   (variable.startsWith("ANTIGRAVITY_CONVERSATION_ID=") && variable.size()>28) ||
                   (variable.startsWith("CODEX_THREAD_ID=") && variable.size()>16) ||
                   (variable.startsWith("CODEX_SESSION_ID=") && variable.size()>17))return true;
            }
        }
    }
#endif
    return false;
}

bool Service::protectsEntry(const QString& id) const {
    const auto entry=entries.value(id);
    return entry && (entry->active || id==selected || comparison.contains(id) || id==inspectionId);
}
void Service::loadIncoming() {
    QSettings prefs(statePath+"/window.ini",QSettings::IniFormat);
    protectView=prefs.value("protect_agent_view",true).toBool();
    const auto bytes=prefs.value("incoming_previews").toByteArray();
    if(bytes.size()<=512*1024)incoming=QJsonDocument::fromJson(bytes).array();
    while(incoming.size()>MaxNotices)incoming.removeLast();
    pruneIncoming();
}
bool Service::writeIncoming(const QJsonArray& next, bool refresh) {
    if(incoming==next)return true;
    QSettings prefs(statePath+"/window.ini",QSettings::IniFormat);
    prefs.setValue("incoming_previews",QJsonDocument(next).toJson(QJsonDocument::Compact));
    prefs.sync();
    if(prefs.status()!=QSettings::NoError)return false;
    incoming=next;
    if(window)window->refreshIncomingButton();
    if(refresh && overviewIncomingOnly && window && !reconciling)reconcile();
    return true;
}
QStringList Service::incomingEntryIds() const {
    QStringList ids;
    QSet<QString> seen;
    auto addId=[&](const QString& id) {
        if(!id.isEmpty() && entries.contains(id) && !seen.contains(id)) {
            seen.insert(id);
            ids.append(id);
        }
    };
    // incoming stores newest first for the notification menu; step in arrival order.
    for(auto i=incoming.size();i-->0;) {
        const auto target=incoming[i].toObject();
        const auto method=target["method"].toString();
        if(method=="zoom" || (method=="inspect" && target["action"]=="open"))addId(target["id"].toString());
        else if(method=="compare")for(const auto& value:target["ids"].toArray())addId(value.toString());
    }
    return ids;
}
QJsonObject Service::notifyIncoming(QJsonObject target) {
    auto next=incoming;
    addNotice(next,target);
    if(!writeIncoming(next))return {{"ok",false},{"error","Could not save incoming preview notification"}};
    return {{"ok",true},{"deferred",true},{"notified",true}};
}
QJsonObject Service::notifyFiles(const QJsonArray& ids) {
    auto next=incoming;
    for(const auto& id:ids)addNotice(next,{{"method","zoom"},{"id",id}});
    if(!writeIncoming(next))return {{"ok",false},{"error","Could not save incoming preview notifications"}};
    return {{"ok",true},{"deferred",true},{"notified",!ids.isEmpty()}};
}
QString Service::noticeLabel(const QJsonObject& target) const {
    const auto method=target["method"].toString();
    auto label=[this](const QString& id) {
        const auto entry=entries.value(id);
        if(!entry)return QString();
        const auto project=projects.value(entry->config.value("project").toString()).toObject().value("label").toString();
        const auto name=entry->config["label"].toString();
        return project.isEmpty()?name:name+" · "+project;
    };
    if(method=="zoom")return label(target["id"].toString());
    if(method=="inspect" && target["action"]=="open" && entries.contains(target["id"].toString()))
        return "Inspect "+label(target["id"].toString());
    if(method=="layout") {
        const auto project=target["project_filter"].toString();
        if(!project.isEmpty() && project!="@ungrouped" && !projects.contains(project))return {};
        const auto targetId=target["selected"].toString();
        if(!targetId.isEmpty() && !entries.contains(targetId))return {};
        const auto section=project=="@ungrouped"?QString("Ungrouped"):projects.value(project).toObject()["label"].toString();
        const auto layout=target["layout"].toString();
        return "Open "+layout+(section.isEmpty()?QString():" · "+section);
    }
    const auto ids=target["ids"].toArray();
    if(method=="compare" && ids.size()==2 && entries.contains(ids[0].toString()) && entries.contains(ids[1].toString()))
        return "Compare "+label(ids[0].toString())+" / "+label(ids[1].toString());
    return {};
}
void Service::pruneIncoming() {
    if(incoming.isEmpty())return;
    auto next=incoming;
    for(auto i=next.size();i-->0;)if(noticeLabel(next[i].toObject()).isEmpty())next.removeAt(i);
    if(!writeIncoming(next,false) && window)window->reportError("Could not update incoming preview notifications");
}
bool Service::dismissIncoming(QJsonArray targets) {
    const auto oldIncoming=incoming;
    QJsonArray next;
    CloseAction action;
    action.selected=selected;
    for(qsizetype i=0;i<oldIncoming.size();++i) {
        const auto item=oldIncoming[i];
        if(targets.contains(item))action.incoming.append({item.toObject(),oldIncoming.size()-1-i});
        else next.append(item);
    }
    if(action.incoming.isEmpty())return true;
    if(!writeIncoming(next,false))return false;
    rememberClose(std::move(action));
    if(overviewIncomingOnly && window && !reconciling)reconcile();
    else if(window)window->navigation();
    return true;
}
QJsonArray Service::mergeClosedIncoming(const QList<ClosedNotice>& notices, QJsonArray* added) const {
    auto next=incoming;
    QJsonArray restored;
    // Closed notices are stored newest-first; restore oldest-first so fromBack offsets stay exact.
    for(auto i=notices.size();i-->0;) {
        const auto& notice=notices[i];
        if(noticeLabel(notice.target).isEmpty() || next.contains(notice.target))continue;
        const auto at=next.size()-std::min(notice.fromBack,next.size());
        next.insert(at,notice.target);
        restored.prepend(notice.target);
    }
    while(next.size()>MaxNotices)next.removeLast();
    if(added) {
        QJsonArray kept;
        for(const auto& item:restored)if(next.contains(item))kept.append(item);
        *added=kept;
    }
    return next;
}

namespace {
class IncomingPanel final : public QDialog {
public:
    explicit IncomingPanel(QWidget* owner):QDialog(owner,Qt::Popup|Qt::FramelessWindowHint) {
        setObjectName("incomingPanel");
        setAccessibleName("Incoming previews");
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_DeleteOnClose);
        setStyleSheet(Popup::listStyle()+R"(
            QLabel { background:transparent; color:palette(text); }
            QLabel#counter { background:palette(midlight); color:palette(link);
                padding:2px 8px; border-radius:10px; }
            QLabel#empty { color:palette(placeholder-text); }
            QFrame#divider { background:palette(mid); border:none; }
            QPushButton { background:transparent; color:palette(text); border:1px solid transparent;
                padding:7px 12px; border-radius:9px; }
            QPushButton:hover { background:palette(midlight); }
            QPushButton:pressed { background:palette(mid); }
            QPushButton#openAll:enabled {
                background:palette(highlight); color:palette(highlighted-text); font-weight:600;
            }
            QPushButton:disabled { color:palette(placeholder-text); }
            QPushButton:focus, QPushButton#openAll:hover { border-color:palette(text); }
        )");
        auto* layout=new QVBoxLayout(this);
        layout->setContentsMargins(16,20,16,19); layout->setSpacing(0);
        auto* header=new QHBoxLayout;
        header->setContentsMargins(10,1,10,11);
        auto* title=new QLabel("Incoming previews");
        title->setFont(Library::type(font(),17,QFont::DemiBold));
        header->addWidget(title);
        counter=new QLabel;
        counter->setObjectName("counter");
        counter->setFont(Library::type(font(),12,QFont::DemiBold));
        header->addStretch(); header->addWidget(counter);
        layout->addLayout(header);
        list=new QListWidget;
        list->setAccessibleName("Incoming previews, newest first");
        list->setObjectName("incomingList");
        list->setFrameShape(QFrame::NoFrame);
        list->setUniformItemSizes(true);
        list->setMouseTracking(true); list->viewport()->setCursor(Qt::PointingHandCursor);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->verticalScrollBar()->setAttribute(Qt::WA_OpaquePaintEvent,false);
        rows=new Library::PreviewRow(list);
        list->setItemDelegate(rows);
        list->installEventFilter(this);
        layout->addWidget(list);
        connect(list,&QListWidget::itemClicked,this,&QDialog::accept);
    }
    void present(QToolButton* button,bool canOpen) {
        auto* column=static_cast<QVBoxLayout*>(layout());
        counter->setNum(list->count());
        if(!list->count()) {
            list->hide(); counter->hide();
            auto* mark=new QLabel;
            mark->setPixmap(Chrome::icon(Chrome::Symbol::Inbox).pixmap(28,28));
            mark->setAlignment(Qt::AlignCenter);
            auto* empty=new QLabel("No incoming previews");
            empty->setObjectName("empty");
            empty->setAlignment(Qt::AlignCenter);
            column->addSpacing(7); column->addWidget(mark); column->addSpacing(6);
            column->addWidget(empty); column->addSpacing(8);
        } else {
            auto* line=new QFrame;
            line->setObjectName("divider"); line->setFixedHeight(1);
            column->addSpacing(9); column->addWidget(line); column->addSpacing(11);
            auto* footer=new QHBoxLayout;
            footer->setContentsMargins(3,0,3,0);
            dismiss=new QPushButton("Dismiss all"); dismiss->setObjectName("dismissAll");
            dismiss->setToolTip("Dismiss these notifications (D) · Undo with Ctrl+Shift+T");
            open=new QPushButton("Open all incoming"); open->setObjectName("openAll");
            open->setEnabled(canOpen); open->setToolTip("Open all in Gallery (A)");
            for(auto* action:{dismiss,open}) {
                action->setAutoDefault(false);
                action->setCursor(Qt::PointingHandCursor);
            }
            footer->addWidget(dismiss); footer->addStretch(); footer->addWidget(open);
            column->addLayout(footer);
            list->setFixedHeight(0);
        }
        ensurePolished();
        const auto* owner=parentWidget();
        const auto pos=button->mapTo(owner,QPoint(0,button->height()));
        const int available=owner->height()-pos.y()-sizeHint().height()-6;
        const int row=Library::PreviewRow::Height;
        list->setFixedHeight(row*qMin(list->count(),qBound(1,available/row,6)));
        setFixedSize(qMin(list->count()?404:318,owner->width()-12),sizeHint().height());
        move(Popup::below(button,width()));
        show();
        if(list->count()) {
            list->setFocus(Qt::PopupFocusReason);
            list->setCurrentRow(-1);
        }
    }
    Library::PreviewRow* rows;
    QListWidget* list;
    QPushButton *open=nullptr,*dismiss=nullptr;
protected:
    void paintEvent(QPaintEvent*) override { Popup::paint(this,17); }
    bool eventFilter(QObject* target,QEvent* event) override {
        if(target==list && event->type()==QEvent::KeyPress) {
            auto* key=static_cast<QKeyEvent*>(event);
            if(key->key()==Qt::Key_Return || key->key()==Qt::Key_Enter || key->key()==Qt::Key_Space) {
                if(list->currentItem())accept();
                return true;
            }
            if(key->key()==Qt::Key_Home || key->key()==Qt::Key_End ||
               (list->currentRow()<0 && (key->key()==Qt::Key_Down || key->key()==Qt::Key_Up))) {
                const bool last=key->key()==Qt::Key_End || key->key()==Qt::Key_Up;
                list->setCurrentRow(last?list->count()-1:0);
                list->scrollToItem(list->currentItem());
                return true;
            }
            if(key->key()==Qt::Key_A || key->key()==Qt::Key_D) {
                keyPressEvent(key);
                return key->isAccepted();
            }
        }
        return QDialog::eventFilter(target,event);
    }
    void keyPressEvent(QKeyEvent* key) override {
        if(key->modifiers()==Qt::NoModifier) {
            if(key->key()==Qt::Key_A && open) { open->click(); return; }
            if(key->key()==Qt::Key_D && dismiss) { dismiss->click(); return; }
        }
        QDialog::keyPressEvent(key);
    }
private:
    QLabel* counter;
};
}

QJsonObject PreviewWindow::incomingPresentation() const {
    const auto* panel=dynamic_cast<IncomingPanel*>(QApplication::activePopupWidget());
    if(!panel)return {{"visible",false}};
    auto box=[this](const QWidget* widget) {
        const auto pos=widget->mapToGlobal(QPoint())-mapToGlobal(QPoint());
        return QJsonObject{{"x",pos.x()},{"y",pos.y()},{"width",widget->width()},{"height",widget->height()}};
    };
    auto info=box(panel);
    info["visible"]=true;
    info["count"]=panel->list->count();
    if(panel->open) {
        info["open_all"]=box(panel->open);
        info["dismiss_all"]=box(panel->dismiss);
        info["list"]=box(panel->list->viewport());
        info["scroll"]=panel->list->verticalScrollBar()->value();
        info["current"]=panel->list->currentRow();
    }
    return info;
}

void PreviewWindow::setupIncomingButton() {
    incomingButton=new QToolButton(this);
    incomingButton->setObjectName("incomingPreviews");
    incomingButton->setAutoRaise(true);
    incomingButton->setIcon(Chrome::icon(Chrome::Symbol::Bell));
    incomingButton->setCursor(Qt::PointingHandCursor);
    incomingButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    incomingButton->setFocusPolicy(Qt::StrongFocus);
    incomingButton->setIconSize({19,19});
    // Reserve both digits even when empty so arrivals cannot shift adjacent targets.
    incomingButton->setFixedWidth(qMax(60,incomingButton->fontMetrics().horizontalAdvance("88")+46));
    connect(incomingButton,&QToolButton::clicked,this,[this] {
        auto* panel=new IncomingPanel(this);
        panel->rows->thumbnail=[this](const QString& id){return overview->cachedThumbnail(id);};
        // Freeze the rows while choosing so a new arrival cannot move a target under the pointer.
        const auto displayed=service->incoming;
        for(const auto& value:displayed) {
            const auto target=value.toObject();
            const auto label=service->noticeLabel(target);
            if(label.isEmpty())continue;
            const auto method=target["method"].toString();
            const auto id=target["id"].toString();
            const auto entry=service->entries.value(id);
            auto title=label;
            auto detail=method=="compare"?QString("Comparison"):QString("Layout");
            auto icon=Chrome::icon(method=="compare"?Chrome::Symbol::Gallery:Chrome::Symbol::Grid);
            if(entry) {
                const auto project=entry->config.value("project").toString();
                const auto name=service->projects.value(project).toObject()["label"].toString();
                title=entry->config["label"].toString();
                detail=entry->config["kind"].toString();
                if(!detail.isEmpty())detail[0]=detail[0].toUpper();
                if(method=="inspect")detail="Inspection";
                if(!name.isEmpty())detail+="  ·  "+name;
                icon=project.isEmpty()?Chrome::icon(Chrome::Symbol::File):projectIcon(project);
            }
            auto* item=new QListWidgetItem(icon,title.simplified(),panel->list);
            item->setToolTip(Qt::convertFromPlainText(label));
            item->setData(Qt::AccessibleDescriptionRole,detail.simplified());
            item->setData(Library::PreviewRow::ThumbnailId,id);
            item->setData(Qt::UserRole,target);
        }
        connect(panel,&QDialog::accepted,this,[this,panel] {
            if(!panel->list->currentItem())return;
            const auto target=panel->list->currentItem()->data(Qt::UserRole).toJsonObject();
            if(service->noticeLabel(target).isEmpty())return;
            if(target["method"]=="compare" && !service->inspectionId.isEmpty()) {
                const auto closed=service->request({{"method","inspect"},{"id",service->inspectionId},{"action","close"}});
                if(!closed["ok"].toBool()) { reportError(closed["error"].toString()); return; }
            }
            const auto result=service->request(target);
            if(!result["ok"].toBool()) { reportError(result["error"].toString()); return; }
            auto next=service->incoming;
            for(auto i=next.size();i-->0;)if(next[i]==target)next.removeAt(i);
            if(!service->writeIncoming(next))reportError("Could not mark this notification as viewed");
        });
        panel->present(incomingButton,!service->incomingEntryIds().isEmpty());
        if(panel->open) {
            connect(panel->open,&QPushButton::clicked,this,[this,panel] { panel->reject(); openAllIncoming(); });
            connect(panel->dismiss,&QPushButton::clicked,this,[this,panel,displayed] {
                panel->reject();
                if(!service->dismissIncoming(displayed))reportError("Could not dismiss notifications");
            });
        }
    });
    refreshIncomingButton();
}
void PreviewWindow::openAllIncoming() {
    const auto ids=service->incomingEntryIds();
    canvas->setFocus(Qt::OtherFocusReason);
    QJsonObject request{{"method","layout"},{"layout","gallery"},
        {"overview_incoming_only",true},{"overview_unviewed_only",false},
        {"project_filter",""},{"group_projects",false}};
    if(!ids.isEmpty())request["selected"]=ids.first();
    const auto result=service->request(request);
    if(!result["ok"].toBool()) { reportError(result["error"].toString()); return; }
    activateWindow();
}
void PreviewWindow::dismissAllIncoming() {
    if(service->incoming.isEmpty())return;
    if(!service->dismissIncoming(service->incoming))reportError("Could not dismiss notifications");
}
void PreviewWindow::refreshIncomingButton() {
    if(!incomingButton)return;
    const auto count=service->incoming.size();
    if(incomingButton->property("pending").toBool()!=(count>0)) {
        incomingButton->setProperty("pending",count>0);
        incomingButton->style()->unpolish(incomingButton);
        incomingButton->style()->polish(incomingButton);
    }
    incomingButton->setText(count?QString::number(count):QString());
    incomingButton->setToolButtonStyle(count?Qt::ToolButtonTextBesideIcon:Qt::ToolButtonIconOnly);
    const auto description=QString("Incoming previews (%1)").arg(count);
    incomingButton->setAccessibleName(description);
    incomingButton->setToolTip(description);
    if(library && library->isVisible())refreshLibrary();
}
