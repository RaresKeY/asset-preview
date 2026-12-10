#include "service.h"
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
static int signalWrite=-1;
static void signalHandler(int) { const char byte=1; if (signalWrite>=0) { const auto ignored=::write(signalWrite,&byte,1); (void)ignored; } }
#endif
int main(int argc,char** argv) {
    if (argc==3 && QByteArray(argv[1])=="--thumbnail-job") return preview::thumbnailJob(argc,argv);
    if(argc==2 && QByteArray(argv[1])=="--check-backends") {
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
    preview::CrashLog crash(preview::CrashLog::stateArgument(argc,argv));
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
    QCommandLineParser parser; parser.addHelpOption();
    parser.addOption({"socket","Private local socket or pipe path","path"});
    parser.addOption({"state","Private state directory","path"});
    parser.addOption({"runtime","Private runtime directory","path"});
    parser.process(app);
    const auto sock=parser.value("socket"), state=parser.value("state");
    if (sock.isEmpty() || state.isEmpty()) { qCritical("Use bin/asset-preview to start the application"); return 2; }
    auto runtimeDir=parser.value("runtime");
    if (runtimeDir.isEmpty()) runtimeDir=preview::isNamedPipePath(sock)?state:QFileInfo(sock).absolutePath();
    QDir().mkpath(runtimeDir);
    lock=std::make_unique<QLockFile>(runtimeDir+"/server.lock");
    lock->setStaleLockTime(0);
    if (!lock->tryLock(0)) { qCritical("Another Asset Preview server holds the lock"); return 3; }
    QString error;
    if (!crash.beginSession(error)) { qCritical("%s",qPrintable(error)); return crash.finish(1); }
    Service service(sock,state,runtimeDir);
    if (!service.start(error)) { qCritical("%s",qPrintable(error)); return crash.finish(1); }
#ifdef _WIN32
    ::SetConsoleCtrlHandler(consoleCtrlHandler, TRUE);
    const int result=app.exec();
    ::SetConsoleCtrlHandler(consoleCtrlHandler, FALSE);
#else
    std::signal(SIGTERM,signalHandler); std::signal(SIGINT,signalHandler);
    int signalPipe[2];
    if (::pipe2(signalPipe,O_NONBLOCK|O_CLOEXEC)) { qCritical("Cannot create signal pipe"); return crash.finish(1); }
    signalWrite=signalPipe[1];
    QSocketNotifier notifier(signalPipe[0],QSocketNotifier::Read);
    QObject::connect(&notifier,&QSocketNotifier::activated,&app,[&app] { app.quit(); });
    const int result=app.exec();
    signalWrite=-1; ::close(signalPipe[0]); ::close(signalPipe[1]);
#endif
    return crash.finish(result);
}
