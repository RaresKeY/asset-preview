#include "thumbnail_job.h"
#include "backend_loader.h"
#include "file_view.h"
#include "platform_compat.h"
#include "preview_cache.h"
#include "theme.h"
#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QProcess>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QSaveFile>
#include <clocale>
#include <cmath>
#include <csignal>
#ifndef _WIN32
#ifdef __linux__
#include <sys/prctl.h>
#include <sys/syscall.h>
#endif
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {
bool privateDirectory(const QString& path) {
    return preview::isPrivateDirectory(path);
}
QImage videoFrame(const QJsonObject& config,const QDir& directory,QString& error,double& position) {
    auto tool=[](const QString& name) {
#ifdef Q_OS_WIN
        const auto local=QDir(QCoreApplication::applicationDirPath()).filePath(name+".exe");
        if (QFileInfo(local).isFile()) return local;
#endif
        return QStandardPaths::findExecutable(name);
    };
    const auto ffmpeg=tool("ffmpeg"),ffprobe=tool("ffprobe");
    if(ffmpeg.isEmpty() || ffprobe.isEmpty()) { error="Video thumbnail tools unavailable"; return {}; }
    const auto path=config["path"].toString();
    const QFileInfo source(path);
    if(!source.isFile() || source.size()>qint64(8)*1024*1024*1024) { error="Video thumbnail source exceeds limits";return {}; }
    // Local containers only: no playlist/network traversal, player, audio or
    // hardware decode context. The owning job group supplies hard cancellation.
    const QStringList input{"-max_alloc","67108864","-probesize","1048576","-analyzeduration","2000000",
        "-protocol_whitelist","file,pipe","-format_whitelist","mov,matroska,webm,avi,mpegts,mpeg,mpegvideo,ogg,gif,asf,flv"};
    auto run=[&](const QString& program,const QStringList& arguments,const QString& output,int timeout) {
        QProcess child;child.setStandardOutputFile(output);child.setStandardErrorFile(QProcess::nullDevice());
#ifndef _WIN32
        child.setChildProcessModifier([owner=::getpid()] {
#ifdef __linux__
            if(::prctl(PR_SET_PDEATHSIG,SIGKILL)<0)_exit(126);
#endif
            if(::getppid()!=owner)_exit(126);
        });
#endif
        child.start(program,arguments);
        if(!child.waitForFinished(timeout)) { child.kill();child.waitForFinished(1000);return false; }
        return child.exitStatus()==QProcess::NormalExit && child.exitCode()==0;
    };
    const auto probePath=directory.filePath("probe.json");
    if(!run(ffprobe,QStringList{"-v","error"}+input+QStringList{"-select_streams","v:0","-show_entries","format=duration:stream=width,height",
        "-of","json",path},probePath,4000)) { error="Cannot probe video thumbnail";return {}; }
    QFile probe(probePath);
    if(!probe.open(QIODevice::ReadOnly) || probe.size()>4096) { error="Invalid video thumbnail metadata";return {}; }
    const auto metadata=QJsonDocument::fromJson(probe.readAll()).object();
    const auto streams=metadata["streams"].toArray();
    if(streams.isEmpty()) { error="No video stream for thumbnail";return {}; }
    const auto stream=streams.at(0).toObject();
    const qint64 pixels=qint64(stream["width"].toInt())*stream["height"].toInt();
    if(pixels<=0 || pixels>32*1024*1024) { error="Video thumbnail dimensions exceed limits";return {}; }
    const double duration=metadata["format"].toObject()["duration"].toString().toDouble();
    position=std::isfinite(duration) && duration>0 && duration<1e8?duration/2:0;
    const auto framePath=directory.filePath("frame.png");
    auto decode=[&] {
        QFile::remove(framePath);
        return run(ffmpeg,QStringList{"-nostdin","-v","error","-y","-threads","1","-filter_threads","1"}+input+
            QStringList{"-ss",QString::number(position,'f',6),"-i",path,"-map","0:v:0","-an","-sn","-dn",
                "-frames:v","1","-vf","scale=w='max(1,min(160,100*dar))':h='max(1,min(100,160/dar))',setsar=1",
                "-c:v","png","-threads","1","-fs","262144",framePath},QProcess::nullDevice(),8000) && QFileInfo(framePath).isFile();
    };
    if(!decode()) { position=0;if(!decode()) { error="Cannot decode video thumbnail";return {}; } }
    QImageReader reader(framePath);
    if(QFileInfo(framePath).size()>256*1024 || reader.size().width()>160 || reader.size().height()>100) {
        error="Invalid video thumbnail output";return {};
    }
    return reader.read();
}
}
QString preview::prepareThumbnailJobs(const QString& runtimeDirectory) {
    // The server holds runtimeDirectory/server.lock for its complete lifetime.
    // Only that instance can own jobs here, so leftovers are safe to reap after
    // reacquiring the lock following an abrupt server exit.
    if (!privateDirectory(runtimeDirectory)) return {};
    const auto root=QDir(runtimeDirectory).filePath("thumbnail-jobs");
    if (!preview::ensurePrivateDirectory(root)) return {};
    QDirIterator jobs(root,{"job-*"},QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks);
    const QRegularExpression name("^job-[A-Za-z0-9]{6}$");
    int scanned=0;
    while (jobs.hasNext() && ++scanned<=256) {
        const auto path=jobs.next();
        if (name.match(jobs.fileName()).hasMatch() && privateDirectory(path)) QDir(path).removeRecursively();
    }
    return root;
}

int preview::thumbnailJob(int argc,char** argv) {
    // A finite task process, never a service or a visible preview window.
#ifdef _WIN32
    ::SetPriorityClass(::GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
#else
    ::setpriority(PRIO_PROCESS,0,19);
#ifdef SYS_ioprio_set
    ::syscall(SYS_ioprio_set,1,0,3<<13); // idle I/O class
#endif
    const rlimit cpu{20,25}, core{0,0};
    ::setrlimit(RLIMIT_CPU,&cpu); ::setrlimit(RLIMIT_CORE,&core);
#endif
    qputenv("QT_QPA_PLATFORM","offscreen");
    for (const auto* name:{"OMP_NUM_THREADS","VTK_SMP_MAX_THREADS","OPENBLAS_NUM_THREADS"}) qputenv(name,"1");
    qputenv("QT_SCALE_FACTOR","1");
    QApplication app(argc,argv); std::setlocale(LC_NUMERIC,"C");
    app.setApplicationName("asset-preview");
    QImageReader::setAllocationLimit(64);
    const QDir directory(app.arguments().at(2));
    QFile request(directory.filePath("request.json"));
    if (!request.open(QIODevice::ReadOnly) || request.size()>64*1024) return 2;
    const auto config=QJsonDocument::fromJson(request.readAll()).object();
    const auto kind=config["kind"].toString();
#ifdef ASSET_PREVIEW_CORE_ONLY
    if (kind!="file") return 2;
#endif
    if (kind!="model" && kind!="material" && kind!="file" && kind!="video") return 2;
    QString error,renderer;
    double frameTime=0;
    QImage image;
    try {
        if(kind=="file") { Theme::apply("dark");image=FilePreview::thumbnail(config,error); }
        else if(kind=="video")image=videoFrame(config,directory,error,frameTime);
        else {
            QLibrary library(preview::backendModulePath("f3d"));
            library.setLoadHints(QLibrary::PreventUnloadHint);
            using Factory=QImage (*)(QJsonObject,QString&,QString&);
            const auto factory=reinterpret_cast<Factory>(resolveBackend(library,"asset_preview_model_thumbnail"));
            image=factory(config,error,renderer);
        }
    } catch (const std::exception& failure) { error=QString::fromUtf8(failure.what()); }
    bool saved=false;
    const auto bound=kind=="model" && config["selection_thumbnail"].toBool()?
        preview::PreviewCache::SelectionThumbnailSize:QSize(256,160);
    if (!image.isNull() && image.width()<=bound.width() && image.height()<=bound.height()) {
        QSaveFile output(directory.filePath("thumbnail.png"));
        saved=output.open(QIODevice::WriteOnly) && image.save(&output,"PNG") && output.commit();
    }
    QSaveFile receipt(directory.filePath("result.json"));
#ifdef _WIN32
    const int nice=10;
#else
    const int nice=::getpriority(PRIO_PROCESS,0);
#endif
    const auto data=QJsonDocument(QJsonObject{{"renderer",renderer.left(256)},{"error",error.left(512)},
        {"nice",nice},{"saved",saved},{"kind",kind},{"frame_time",frameTime}}).toJson(QJsonDocument::Compact);
    if (!receipt.open(QIODevice::WriteOnly) || receipt.write(data)!=data.size() || !receipt.commit()) return 2;
    return saved?0:1;
}
