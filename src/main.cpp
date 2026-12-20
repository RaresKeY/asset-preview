#include "service.h"
#include "desktop_entry.h"
#include "build_features.h"
#include <QJsonDocument>
#include <QTimer>
#include <cstdio>
#include "crash_log.h"
#include "platform_compat.h"
#include "thumbnail_job.h"
#include "backend_loader.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QMetaObject>
#include <QMessageBox>
#ifdef Q_OS_MACOS
#include <QAction>
#include <QMenu>
#endif
#include <QSocketNotifier>
#include <QSurfaceFormat>
#include <clocale>
#include <csignal>
#include <memory>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#ifdef _WIN32
static BOOL WINAPI consoleCtrlHandler(DWORD) {
    if (auto* app = QCoreApplication::instance()) {
        QMetaObject::invokeMethod(app, &QCoreApplication::quit, Qt::QueuedConnection);
        return TRUE;
    }
    return FALSE;
}
#else
static volatile std::sig_atomic_t signalWrite=-1;
static bool signalChannel(int (&fds)[2]) {
#ifdef __linux__
    return ::pipe2(fds,O_NONBLOCK|O_CLOEXEC)==0;
#else
    if (::pipe(fds)!=0) return false;
    for (int fd:fds) {
        const int flags=::fcntl(fd,F_GETFL);
        if (flags<0 || ::fcntl(fd,F_SETFL,flags|O_NONBLOCK)<0 || ::fcntl(fd,F_SETFD,FD_CLOEXEC)<0) {
            ::close(fds[0]); ::close(fds[1]);
            return false;
        }
    }
    return true;
#endif
}
static void signalHandler(int) { const char byte=1; if (signalWrite>=0) { const auto ignored=::write(signalWrite,&byte,1); (void)ignored; } }
#endif
int main(int argc,char** argv) {
    if (argc==3 && QByteArray(argv[1])=="--thumbnail-job") return preview::thumbnailJob(argc,argv);
    if (argc==2 && QByteArray(argv[1])=="--capabilities") {
        const auto payload=QJsonDocument(preview::buildFeatures()).toJson(QJsonDocument::Compact);
        std::puts(payload.constData());
        return 0;
    }
    if(argc==2 && QByteArray(argv[1])=="--check-backends") {
        if constexpr (!preview::richBackends) {
            std::puts("Core build: no optional renderer modules required");
            return 0;
        }
        QCoreApplication app(argc,argv);
        try {
            for(const auto& [name,symbol]:{std::pair{"f3d","asset_preview_create_model_worker"},
                std::pair{"mpv","asset_preview_create_video"},std::pair{"mpv","asset_preview_create_audio"}
#if ASSET_PREVIEW_HAS_INSPECTION
                ,std::pair{"inspection","asset_preview_create_inspection"}
#endif
            }) {
                QLibrary library(preview::backendModulePath(name));
                library.setLoadHints(QLibrary::PreventUnloadHint); preview::resolveBackend(library,symbol);
            }
            return 0;
        } catch(const std::exception& error) { qCritical("%s",error.what()); return 1; }
    }
    // Keep the singleton lock until Qt teardown and crash-marker cleanup finish.
    std::unique_ptr<QLockFile> lock;
    const bool desktop=(argc>=2 && QByteArray(argv[1])=="--desktop")
#ifdef Q_OS_MACOS
        || argc==1
#endif
        ;
    preview::DesktopPaths paths;
    if (desktop) {
        paths=preview::desktopPaths();
        if (!preview::ensurePrivateDirectory(paths.runtime) || !preview::ensurePrivateDirectory(paths.state)) {
            qCritical("Cannot create private Asset Preview directories");
            return 2;
        }
    }
    preview::CrashLog crash(desktop?paths.state:preview::CrashLog::stateArgument(argc,argv));
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3,3); format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24); format.setStencilBufferSize(8); format.setSamples(0);
    QSurfaceFormat::setDefaultFormat(format);
    // A native overlay must not make unrelated raster siblings native too.
    QCoreApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
    QApplication app(argc,argv);
    // Qt adopts the desktop locale; libmpv requires C numeric formatting.
    std::setlocale(LC_NUMERIC,"C");
    app.setApplicationName("asset-preview"); app.setApplicationDisplayName("Asset Preview");
    app.setDesktopFileName(qEnvironmentVariable("ASSET_PREVIEW_DESKTOP_ID", "asset-preview")); app.setQuitOnLastWindowClosed(false);
    app.setApplicationVersion(ASSET_PREVIEW_VERSION);
    QCommandLineParser parser; parser.addHelpOption(); parser.addVersionOption();
    parser.addOption({"desktop","Show the desktop window or forward files to the current instance"});
    parser.addPositionalArgument("file","Local files to open in desktop mode","[file...]");
    parser.addOption({"socket","Private local socket or pipe path","path"});
    parser.addOption({"state","Private state directory","path"});
    parser.addOption({"runtime","Private runtime directory","path"});
    parser.process(app);
    if (desktop && (parser.isSet("state") || parser.isSet("runtime") || parser.isSet("socket"))) {
        qCritical("Desktop mode uses the per-user service paths");
        return 2;
    }
    const auto sock=desktop?paths.endpoint:parser.value("socket");
    const auto state=desktop?paths.state:parser.value("state");
    if (sock.isEmpty() || state.isEmpty()) { qCritical("Use bin/asset-preview to start the application"); return 2; }
    auto runtimeDir=desktop?paths.runtime:parser.value("runtime");
    if (runtimeDir.isEmpty()) runtimeDir=preview::isNamedPipePath(sock)?state:QFileInfo(sock).absolutePath();
    QDir().mkpath(runtimeDir);
    lock=std::make_unique<QLockFile>(runtimeDir+"/server.lock");
    lock->setStaleLockTime(0);
    QString error;
    auto report=[desktop](const QString& reason) {
        qCritical("%s",qPrintable(reason));
        if (desktop && (QApplication::platformName()=="cocoa" || QApplication::platformName()=="windows")) {
            QMessageBox dialog(QMessageBox::Critical,"Asset Preview",QString(),QMessageBox::Ok);
            dialog.setTextFormat(Qt::PlainText);
            dialog.setText(reason);
            dialog.exec();
        }
    };
    if (!lock->tryLock(0)) {
        if (desktop && preview::forwardDesktopRequest(sock,preview::desktopRequest(parser.positionalArguments()),error)) return 0;
        report(error.isEmpty()?"Another Asset Preview server holds the lock":error);
        return 3;
    }
    if (!crash.beginSession(error)) { report(error); return crash.finish(1); }
    Service service(sock,state,runtimeDir);
    if (!service.start(error)) { report(error); return crash.finish(1); }
#ifdef Q_OS_MACOS
    QMenu dock;
    if (app.platformName()=="cocoa") {
        QObject::connect(dock.addAction("Show Asset Preview"),&QAction::triggered,&service,
                         [&service] { service.openDesktopFiles({}); });
        dock.setAsDockMenu();
    }
#endif
    if (desktop) service.openDesktopFiles(parser.positionalArguments());
#ifdef _WIN32
    ::SetConsoleCtrlHandler(consoleCtrlHandler, TRUE);
    const int result=app.exec();
    ::SetConsoleCtrlHandler(consoleCtrlHandler, FALSE);
#else
    std::signal(SIGTERM,signalHandler); std::signal(SIGINT,signalHandler);
    int signalPipe[2];
    if (!signalChannel(signalPipe)) { qCritical("Cannot create signal pipe"); return crash.finish(1); }
    signalWrite=signalPipe[1];
    QSocketNotifier notifier(signalPipe[0],QSocketNotifier::Read);
    QObject::connect(&notifier,&QSocketNotifier::activated,&app,[&app] { app.quit(); });
    const int result=app.exec();
    signalWrite=-1; ::close(signalPipe[0]); ::close(signalPipe[1]);
#endif
    return crash.finish(result);
}
