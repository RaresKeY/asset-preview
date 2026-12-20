#include "theme.h"
#include "agy_conversation.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStandardPaths>
#include <QVBoxLayout>
#ifdef __linux__
#include <unistd.h>
#endif

namespace {
// Pin the loopback listening socket so a recycled port cannot receive a stale token.
QByteArray listener(const QString& address) {
#ifdef __linux__
    const bool ipv6=address.startsWith("[::1]:");
    const auto port=address.section(':',-1).toUShort();
    if (!port) return {};
    const auto endpoint=(ipv6?QByteArray("00000000000000000000000001000000:"):QByteArray("0100007F:"))
        +QByteArray::number(port,16).rightJustified(4,'0').toUpper();
    QFile table(ipv6?"/proc/net/tcp6":"/proc/net/tcp");
    if (!table.open(QIODevice::ReadOnly)) return {};
    while (true) {
        const auto line=table.readLine();
        if (line.isEmpty()) return {};
        const auto fields=line.simplified().split(' ');
        if (fields.size()>9 && fields[1]==endpoint && fields[3]=="0A" && fields[7]==QByteArray::number(getuid())) return fields[9];
    }
#else
    (void)address;
    return {};
#endif
}
QString displayStep(const QJsonObject& record) {
    const auto type=record["type"].toString();
    auto content=record["content"].toString().trimmed();
    if (type=="USER_INPUT") {
        const QString start="<USER_REQUEST>", end="</USER_REQUEST>";
        const auto boundary=content.lastIndexOf(end);
        if (content.startsWith(start) && boundary>=start.size())
            content=content.mid(start.size(),boundary-start.size()).trimmed();
        return "You\n"+content;
    }
    if (type=="SYSTEM_MESSAGE") {
        // agy's native inbox wraps delivered messages inside a system event.
        const QString marker="\n<SYSTEM_MESSAGE>\n[Message] ";
        const auto header=content.indexOf(marker);
        const auto body=content.indexOf(" content=",header+marker.size());
        const auto end=content.lastIndexOf("\n</SYSTEM_MESSAGE>");
        if (header>=0 && body>=0 && end>=body+9) return "Inbox\n"+content.mid(body+9,end-body-9);
    }
    if (type=="PLANNER_RESPONSE") {
        QStringList tools;
        for (auto call:record["tool_calls"].toArray()) {
            const auto name=call.toObject()["name"].toString();
            if (!name.isEmpty()) tools.append(name);
        }
        if (!tools.isEmpty()) content+=(content.isEmpty()?"":"\n")+tools.join(", ");
        if (!content.isEmpty()) return "agy\n"+content;
    }
    if (type=="GENERIC" && !content.isEmpty()) return "Tool result\n"+content.left(2048);
    return {};
}
}

void AgyChannels::remember(const QString& id,const QJsonObject& channel) {
    static const QRegularExpression local(R"(\A(localhost|127\.0\.0\.1|\[::1\]):[0-9]{1,5}\z)");
    auto address=channel["address"].toString();
    const auto token=channel["token"].toString();
    if (id.isEmpty() || !local.match(address).hasMatch() || token.isEmpty() || token.size()>4096 || token.contains(QChar::Null)) return;
    if (address.startsWith("localhost:")) {
        const auto port=address.section(':',-1);
        address="127.0.0.1:"+port;
        if (listener(address).isEmpty()) address="[::1]:"+port;
    }
    const auto inode=listener(address);
    if (!inode.isEmpty()) channels.insert(id,new Channel{address,token,inode});
}

QProcessEnvironment AgyChannels::environment(const QString& id) const {
    QProcessEnvironment env;
    const auto* channel=channels.object(id);
    if (!channel || listener(channel->address)!=channel->inode) return env;
    for (const auto* key:{"HOME","PATH","LANG","XDG_RUNTIME_DIR"})
        if (qEnvironmentVariableIsSet(key)) env.insert(key,qEnvironmentVariable(key));
    env.insert("ANTIGRAVITY_LS_ADDRESS",channel->address);
    env.insert("ANTIGRAVITY_CSRF_TOKEN",channel->token);
    env.insert("ANTIGRAVITY_CONVERSATION_ID",id);
    return env;
}

AgyConversation::AgyConversation(QString conversation,AgyChannels& channels,QWidget* parent)
    :QWidget(parent),id(std::move(conversation)),channels(channels) {
    path=QDir::homePath()+"/.gemini/antigravity-cli/brain/"+id+"/.system_generated/logs/transcript.jsonl";
    auto* layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    auto* title=new QLabel("agy · "+id.left(8),this);
    title->setToolTip(id);
    layout->addWidget(title);
    history=new QPlainTextEdit(this);
    history->setReadOnly(true);
    history->setPlaceholderText("Waiting for this conversation’s transcript…");
    layout->addWidget(history,1);
    draft=new QPlainTextEdit(this);
    draft->setObjectName("agyDraft");
    draft->setPlaceholderText("Message this agy session…");
    draft->setMaximumHeight(draft->fontMetrics().lineSpacing()*5+12);
    layout->addWidget(draft);
    auto* actions=new QHBoxLayout;
    status=new QLabel(this);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    actions->addWidget(status,1);
    sendButton=new QPushButton("Send",this);
    sendButton->setProperty("agentAction",true);
    sendButton->setStyleSheet(Theme::actions());
    sendButton->setCursor(Qt::PointingHandCursor);
    sendButton->setObjectName("agySend");
    sendButton->setEnabled(false);
    actions->addWidget(sendButton);
    layout->addLayout(actions);
    connect(sendButton,&QPushButton::clicked,this,&AgyConversation::send);
    connect(draft,&QPlainTextEdit::textChanged,this,[this] {
        sendButton->setEnabled(!pending && !draft->toPlainText().trimmed().isEmpty());
    });
    debounce.setSingleShot(true);
    debounce.setInterval(120);
    connect(&debounce,&QTimer::timeout,this,&AgyConversation::refresh);
    const auto changed=[this] { if (!debounce.isActive()) debounce.start(); };
    connect(&watcher,&QFileSystemWatcher::fileChanged,this,changed);
    connect(&watcher,&QFileSystemWatcher::directoryChanged,this,changed);
}

void AgyConversation::showEvent(QShowEvent* event) { QWidget::showEvent(event); refresh(); }
void AgyConversation::hideEvent(QHideEvent* event) {
    debounce.stop();
    const auto paths=watcher.files()+watcher.directories();
    if (!paths.isEmpty()) watcher.removePaths(paths);
    QWidget::hideEvent(event);
}

void AgyConversation::refresh() {
    // Watch the nearest existing parent as well as the file. Agy may create
    // the log after registration or replace it atomically during a turn.
    auto dir=QFileInfo(path).dir();
    while (!dir.exists() && !dir.isRoot()) dir=QDir(QFileInfo(dir.absolutePath()).absolutePath());
    const auto folder=dir.absolutePath();
    for (const auto& previous:watcher.directories()) if (previous!=folder) watcher.removePath(previous);
    if (!watcher.directories().contains(folder)) watcher.addPath(folder);
    QFile file(path);
    QStringList messages;
    if (QFileInfo(path).isFile() && file.open(QIODevice::ReadOnly)) {
        if (!watcher.files().contains(path)) watcher.addPath(path);
        constexpr int tailBytes=512*1024;
        const auto offset=qMax<qint64>(0,file.size()-tailBytes);
        file.seek(offset);
        auto lines=file.read(tailBytes).split('\n');
        if (offset && !lines.isEmpty()) lines.removeFirst();
        for (const auto& line:lines) {
            const auto message=displayStep(QJsonDocument::fromJson(line).object());
            if (!message.isEmpty()) messages.append(message);
        }
    }
    steps=messages.size();
    const auto text=messages.join("\n\n");
    if (text==history->toPlainText()) return;
    auto* scroll=history->verticalScrollBar();
    const auto position=scroll->value();
    const bool following=position>=scroll->maximum();
    history->setPlainText(text);
    scroll->setValue(following?scroll->maximum():position);
}

bool AgyConversation::canRelease() const {
    return !pending && draft->document()->isEmpty();
}

void AgyConversation::pasteReference(const QString& image,const QString& context) {
    draft->appendPlainText(image+(context.isEmpty()?QString():"\n"+context));
    draft->setFocus();
}

void AgyConversation::send() {
    const auto text=draft->toPlainText();
    if (pending || text.trimmed().isEmpty()) return;
    if (text.toUtf8().size()>32768 || text.contains(QChar::Null)) {
        status->setText("Use up to 32 KiB of message text."); return;
    }
    const auto env=channels.environment(id);
    if (env.isEmpty()) {
        status->setText("Reconnect a preview from this live agy session to enable Send."); return;
    }
    const auto program=QStandardPaths::findExecutable("agy");
    if (program.isEmpty()) { status->setText("The agy executable is unavailable."); return; }
    pending=new QProcess(this);
    auto* process=pending;
    process->setProcessEnvironment(env);
    process->setStandardErrorFile(QProcess::nullDevice());
    sendButton->setEnabled(false);
    status->setText("Sending…");
    auto finish=[this,process](const QString& result) {
        pending=nullptr; status->setText(result);
        sendButton->setEnabled(!draft->toPlainText().trimmed().isEmpty());
        process->deleteLater();
    };
    connect(process,&QProcess::errorOccurred,this,[finish](QProcess::ProcessError error) {
        if (error==QProcess::FailedToStart) finish("Could not start agy. Your draft is saved here.");
    });
    connect(process,&QProcess::finished,this,[this,text,process,finish](int code,QProcess::ExitStatus exit) {
        const auto reply=QJsonDocument::fromJson(process->readAllStandardOutput()).object()["response"].toObject()["sendMessage"].toObject();
        if (exit==QProcess::NormalExit && !code && reply["recipientId"]==id && reply["content"]==text) {
            if (draft->toPlainText()==text) draft->clear();
            finish("Accepted by agy.");
        } else finish("Delivery unconfirmed. Check the conversation before retrying.");
    });
    // Ordinary agent messages arrive through the native inbox; --as-user is
    // reserved for provider sidecars. No input is injected into the owner PTY.
    process->start(program,{"agentapi","send-message",id,text});
    QTimer::singleShot(15000,process,[process] { if (process->state()!=QProcess::NotRunning) process->kill(); });
}
