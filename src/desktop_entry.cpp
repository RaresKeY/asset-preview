#include "desktop_entry.h"
#include "registry_limits.h"
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QThread>
#ifndef Q_OS_WIN
#include <unistd.h>
#endif

namespace preview {
DesktopPaths desktopPaths() {
    // These are also the defaults for bin/asset-preview. Keep the socket short
    // on Darwin, where the application support directory can exceed sun_path.
    const auto home=QDir::homePath();
#ifdef Q_OS_WIN
    const auto base=qEnvironmentVariable("LOCALAPPDATA",home+"/AppData/Local")+"/AssetPreview";
    const auto runtime=base+"/runtime", state=base+"/state";
#elif defined(Q_OS_MACOS)
    const auto runtime=QString("/tmp/asset-preview-%1").arg(::getuid());
    const auto state=home+"/Library/Application Support/Asset Preview";
#else
    const auto runtime=qEnvironmentVariable("XDG_RUNTIME_DIR",QString("/tmp/asset-preview-%1").arg(::getuid()))+"/asset-preview";
    const auto state=qEnvironmentVariable("XDG_STATE_HOME",home+"/.local/state")+"/asset-preview";
#endif
    DesktopPaths paths;
    paths.state=QDir(qEnvironmentVariable("ASSET_PREVIEW_STATE_DIR",state)).absolutePath();
    paths.runtime=QDir(qEnvironmentVariable("ASSET_PREVIEW_RUNTIME_DIR",runtime)).absolutePath();
#ifdef Q_OS_WIN
    const auto identity=QDir::toNativeSeparators(paths.runtime).toLower().toUtf8();
    paths.endpoint=QStringLiteral(R"(\\.\pipe\asset-preview-)")+
        QString::fromLatin1(QCryptographicHash::hash(identity,QCryptographicHash::Sha256).toHex().left(16));
#else
    paths.endpoint=QDir(paths.runtime).filePath("preview.sock");
#endif
    return paths;
}

QJsonObject desktopRequest(const QStringList& files) {
    if (files.isEmpty()) return {{"method","show"}};
    QJsonArray paths;
    for (const auto& file:files) paths.append(QFileInfo(file).absoluteFilePath());
    return {{"method","open"},{"paths",paths}};
}

bool forwardDesktopRequest(const QString& endpoint,const QJsonObject& request,QString& error) {
    const auto message=QJsonDocument(request).toJson(QJsonDocument::Compact)+'\n';
    if (message.size()>MaxMessage) {
        error="Too many files for one open request";
        return false;
    }
    QDeadlineTimer deadline(5000);
    QLocalSocket socket;
    // A second launch can encounter the lock during registry restoration.
    // Only retry connection establishment. Never repeat an accepted request.
    do {
        socket.connectToServer(endpoint);
        if (socket.waitForConnected(int(deadline.remainingTime()))) break;
        socket.abort();
        QThread::msleep(40);
    } while (!deadline.hasExpired());
    error="Could not contact the running Asset Preview window";
    if (socket.state()!=QLocalSocket::ConnectedState || socket.write(message)!=message.size()) return false;
    socket.setReadBufferSize(1024*1024);
    while (!socket.canReadLine()) {
        if (deadline.hasExpired() || !socket.waitForReadyRead(int(deadline.remainingTime()))) return false;
    }
    const auto result=QJsonDocument::fromJson(socket.readLine()).object();
    if (result.value("ok").toBool()) return true;
    error=result.value("error").toString("Invalid response from Asset Preview");
    return false;
}
}
