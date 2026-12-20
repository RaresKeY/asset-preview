#include "chrome.h"
#include "incoming_previews.h"
#include "library_rail.h"
#include "service.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QMenuBar>
#include <QMenu>
#include <QSettings>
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

void PreviewWindow::setupIncomingButton() {
    incomingButton=new QToolButton(this);
    incomingButton->setObjectName("incomingPreviews");
    incomingButton->setAutoRaise(true);
    incomingButton->setIcon(Chrome::icon(Chrome::Symbol::Bell));
    incomingButton->setCursor(Qt::PointingHandCursor);
    incomingButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    incomingButton->setPopupMode(QToolButton::InstantPopup);
    auto* menu=new QMenu(incomingButton);
    menu->setToolTipsVisible(true);
    menu->setStyleSheet("QMenu { menu-scrollable: 1; }");
    incomingButton->setMenu(menu);
    incomingButton->setFocusPolicy(Qt::StrongFocus);
    incomingButton->setIconSize({19,19});
    connect(menu,&QMenu::aboutToShow,this,[this,menu] {
        menu->clear();
        const auto displayed=service->incoming;
        if(displayed.isEmpty()) {
            menu->addAction("No incoming previews")->setEnabled(false);
            return;
        }
        menu->addSection("Incoming previews");
        // Freeze the rows while choosing so a new arrival cannot move a target under the pointer.
        for(const auto& value:displayed) {
            const auto target=value.toObject();
            const auto label=service->noticeLabel(target);
            if(label.isEmpty())continue;
            auto* item=menu->addAction(menu->fontMetrics().elidedText(label,Qt::ElideRight,std::min(420,width()-50)).replace("&","&&"));
            item->setToolTip(label);
            connect(item,&QAction::triggered,this,[this,target] {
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
        }
        menu->addSeparator();
        auto* openAll=menu->addAction("Open &all incoming");
        openAll->setEnabled(!service->incomingEntryIds().isEmpty());
        connect(openAll,&QAction::triggered,this,[this] { openAllIncoming(); });
        connect(menu->addAction("&Dismiss all"),&QAction::triggered,this,[this,displayed] {
            if(!service->dismissIncoming(displayed))reportError("Could not dismiss notifications");
        });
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
