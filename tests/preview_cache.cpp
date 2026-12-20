#include "../src/preview_cache.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QTemporaryDir>
#include <QDateTime>
#include <iostream>
#include <stdexcept>
#include <atomic>
#include <thread>
#include <vector>
using namespace preview;
void expect(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
QString key(int i) { return QString::fromLatin1(QCryptographicHash::hash(QByteArray::number(i),QCryptographicHash::Sha256).toHex()); }
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv); QTemporaryDir temp;
    expect(sha256({}).toHex()=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","empty SHA-256 known vector");
    const auto abc=sha256("abc");
    expect(abc.toHex()=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","SHA-256 known vector");
    expect(sha256("next input")==QCryptographicHash::hash("next input",QCryptographicHash::Sha256),"successive SHA-256 calls reset the prior input");
    std::vector<QByteArray> inputs,expected;
    for(int size:{0,1,55,56,63,64,65,220,4096,1024*1024}) {
        QByteArray bytes(size,Qt::Uninitialized);
        for(int i=0;i<size;++i)bytes[i]=char(i*37);
        inputs.push_back(bytes); expected.push_back(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256));
    }
    std::atomic_bool correct=true; std::vector<std::thread> workers;
    for(int thread=0;thread<4;++thread)workers.emplace_back([&] {
        for(int pass=0;pass<32;++pass)for(size_t i=0;i<inputs.size();++i)
            if(sha256(inputs[i])!=expected[i])correct=false;
    });
    for(auto& worker:workers)worker.join();
    expect(correct && abc.toHex()=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","SHA-256 reset, retained result and independent worker contexts");
    qputenv("ASSET_PREVIEW_SMALL_CACHE",(temp.path()+"/cache").toUtf8());
    qputenv("ASSET_PREVIEW_TEXTURE_CACHE",(temp.path()+"/textures").toUtf8());
    PreviewCache cache;
    for (int i=0;i<5;++i) {
        QImage image(4096,2048,QImage::Format_RGBA8888); image.fill(Qt::red);
        cache.identify(key(i),"image",QString("/assets/image-%1.png").arg(i));
        cache.put(key(i),{std::move(image),{4096,2048},{}});
    }
    expect(cache.metrics()["bytes"].toInteger()==PreviewCache::RamLimit,"RAM quota");
    expect(cache.take(key(0)).image.isNull(),"least recently used eviction");
    const auto diagnostic=cache.metrics()["diagnostics"].toObject();
    expect(diagnostic["counters"].toObject()["ram.unused_evict"].toInt()>0 &&
        diagnostic["counters"].toObject()["ram.recent_refaults"].toInt()==1,"real cache eviction churn observed");
    auto taken=cache.take(key(1)); expect(!taken.image.isNull(),"eligible payload reused");
    expect(cache.metrics()["bytes"].toInteger()==96*PreviewCache::MiB,"taking transfers accounting");
    QImage large(4096,4096,QImage::Format_RGBA8888); large.fill(Qt::blue);
    cache.put(key(10),{std::move(large),{4096,4096},{}});
    expect(cache.take(key(10)).image.isNull(),"per-item refusal");
    cache.clear();
    auto wave=std::make_shared<AudioWaveform>(); wave->duration=2; wave->channels=2; wave->peak=.5;
    wave->bins[0]={-.25f,.25f,-.5f,.5f};
    cache.put(key(11),{{},{},wave}); cache.clear();
    const auto restored=cache.take(key(11),true).waveform;
    expect(restored && restored->bins==wave->bins && restored->duration==2,"waveform disk round trip");
    QImage thumb(160,100,QImage::Format_RGBA8888); thumb.fill(QColor(20,130,80,150));
    cache.putThumbnail(key(12),thumb); cache.clear();
    expect(cache.thumbnail(key(12))==thumb,"thumbnail disk round trip");
    QImage detail(PreviewCache::DetailSize,QImage::Format_RGBA8888); detail.fill(Qt::red);
    const auto baseBytes=cache.metrics()["thumbnail_bytes"].toInteger();
    cache.putDetail(key(12),detail);
    expect(cache.peekDetail(key(12))==detail && cache.peekThumbnail(key(12))==thumb,"detail retains fallback");
    expect(cache.metrics()["thumbnail_bytes"].toInteger()==baseBytes+detail.sizeInBytes(),"detail uses thumbnail budget");
    cache.clear();
    expect(cache.thumbnail(key(12))==thumb && cache.peekDetail(key(12)).isNull(),"detail never reaches disk");
    QFile corrupt(temp.path()+"/cache/v1-"+key(12)+".bin"); expect(corrupt.open(QIODevice::WriteOnly),"corruption fixture"); corrupt.write("broken"); corrupt.close();
    cache.clear(); expect(cache.thumbnail(key(12)).isNull(),"corrupt disk entry rejected");
    cache.putThumbnail(key(12),thumb); cache.clear(); expect(!cache.thumbnail(key(12)).isNull(),"corrupt entry repaired");
    { QFile old(temp.path()+"/cache/v1-"+key(12)+".bin"); expect(old.open(QIODevice::ReadOnly),"expiry fixture");
      expect(old.setFileTime(QDateTime::currentDateTimeUtc().addDays(-31),QFileDevice::FileModificationTime),"expiry timestamp"); }
    cache.clear(); expect(cache.thumbnail(key(12)).isNull(),"unused entries expire on use");
    const auto asset=temp.path()+"/asset.png";
    { QFile f(asset); expect(f.open(QIODevice::WriteOnly),"source fixture"); f.write("first"); }
    const auto before=sourceCacheKey("image-v1",asset);
    { QFile f(asset+".next"); expect(f.open(QIODevice::WriteOnly),"replacement fixture"); f.write("other"); f.close(); QFile::remove(asset); QFile::rename(asset+".next",asset); }
    expect(before!=sourceCacheKey("image-v1",asset),"atomic same-size source replacement invalidates");
    const auto foreign=temp.path()+"/cache/keep.txt";
    { QFile f(foreign); expect(f.open(QIODevice::WriteOnly),"unrelated fixture"); f.write("preserve"); }
    cache.clear();
    for (int i=100;i<356;++i) cache.putThumbnail(key(i),thumb);
    for (int i=100;i<356;++i) expect(!cache.peekThumbnail(key(i)).isNull(),"all 256 tile thumbnails fit without eviction");
    expect(cache.metrics()["thumbnail_bytes"].toInteger()<=PreviewCache::ThumbnailRamLimit,"thumbnail RAM subquota");
    qint64 bytes=0; for (const auto& f:QDir(temp.path()+"/cache").entryInfoList({"v1-*.bin"},QDir::Files)) bytes+=f.size();
    expect(bytes<=PreviewCache::DiskLimit,"disk quota");
    // Protected visible thumbnails must survive overflow thumbnail admissions
    // and full-image payload unloads without exceeding RAM quotas.
    cache.clear(true);
    QSet<QString> pinned;
    for (int i=1000;i<1020;++i) {
        const auto k=key(i); pinned.insert(k);
        cache.putThumbnail(k,thumb);
    }
    const int ownerA=0;
    cache.setProtectedThumbnails(pinned,&ownerA);
    for (int i=1020;i<1340;++i) cache.putThumbnail(key(i),thumb);
    for (int i=0;i<5;++i) {
        QImage payload(4096,2048,QImage::Format_RGBA8888); payload.fill(Qt::green);
        cache.put(key(2000+i),{std::move(payload),{4096,2048},{}});
    }
    for (const auto& k:pinned) expect(!cache.peekThumbnail(k).isNull(),"protected thumbnails survived overflow and payload eviction");
    expect(cache.metrics()["entries"].toInt()<=PreviewCache::EntryLimit,"entry limit preserved with protected thumbnails");
    expect(cache.metrics()["bytes"].toInteger()<=PreviewCache::RamLimit,"RAM limit preserved with protected thumbnails");
    expect(cache.metrics()["thumbnail_bytes"].toInteger()<=PreviewCache::ThumbnailRamLimit,"thumbnail subquota preserved with protected thumbnails");
    // Disk-only thumbnail writes populate disk without evicting RAM entries.
    const auto evictionsBeforeDiskOnly=cache.metrics()["evictions"].toInteger();
    const auto diskOnlyKey=key(3000);
    cache.putThumbnail(diskOnlyKey,thumb,{PreviewCache::ThumbnailWidth,PreviewCache::ThumbnailHeight},false);
    expect(cache.peekThumbnail(diskOnlyKey).isNull(),"disk-only thumbnail skipped RAM admission");
    expect(cache.hasDiskThumbnail(diskOnlyKey),"disk-only thumbnail persisted on disk");
    expect(cache.metrics()["evictions"].toInteger()==evictionsBeforeDiskOnly,"disk-only thumbnail caused no RAM eviction");
    // When every RAM slot is protected, unprotected admissions must refuse instead of evicting protected thumbnails.
    cache.clear();
    QSet<QString> fullPinned;
    for (int i=4000;i<4000+PreviewCache::EntryLimit;++i) {
        const auto k=key(i); fullPinned.insert(k);
        cache.putThumbnail(k,thumb);
    }
    cache.setProtectedThumbnails(fullPinned,&ownerA);
    cache.putDetail(key(4000),detail);
    expect(cache.peekDetail(key(4000)).isNull(),"optional detail cannot displace protected tiles");
    cache.putThumbnail(key(5000),thumb);
    {
        QImage payload(2048,2048,QImage::Format_RGBA8888); payload.fill(Qt::yellow);
        cache.put(key(5001),{std::move(payload),{2048,2048},{}});
    }
    expect(cache.peekThumbnail(key(5000)).isNull() && !cache.hasImage(key(5001)),"unprotected admissions refused when all slots are protected");
    expect(cache.metrics()["entries"].toInt()==PreviewCache::EntryLimit,"entry cap held when all slots are protected");
    for (const auto& k:fullPinned) expect(!cache.peekThumbnail(k).isNull(),"all protected thumbnails stayed resident");
    cache.setProtectedThumbnails({},&ownerA);
    cache.putThumbnail(key(5002),thumb);
    expect(!cache.peekThumbnail(key(5002)).isNull(),"unprotecting restored normal LRU admission");
    cache.clear(true); expect(QFile::exists(foreign),"cleanup preserves unrelated files");
    expect(QDir(temp.path()+"/cache").entryList({"v1-*.bin"},QDir::Files).isEmpty(),"clear removes only owned data");
    const auto textures=temp.path()+"/textures"; expect(QDir().mkdir(textures),"old texture cache fixture");
    expect(QFile::setPermissions(textures,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner),"private texture directory");
    { QFile marker(textures+"/.asset-preview-textures"); expect(marker.open(QIODevice::WriteOnly),"texture marker"); marker.write("Asset Preview texture derivatives v1\n"); }
    for (int i=0;i<3;++i) { QFile f(textures+"/v1-"+key(500+i)+".glb"); expect(f.open(QIODevice::WriteOnly) && f.resize(80*PreviewCache::MiB),"legacy sparse derivative"); }
    PreviewCache migrated; migrated.putThumbnail(key(520),thumb);
    qint64 textureBytes=0; for (const auto& f:QDir(textures).entryInfoList({"v1-*.glb"},QDir::Files)) textureBytes+=f.size();
    expect(textureBytes<=224*PreviewCache::MiB && migrated.metrics()["disk_entries"].toInt()>0,"legacy quota migrated before small-cache admission");
    const auto link=temp.path()+"/link"; expect(QFile::link(temp.path()+"/cache",link),"symlink fixture");
    qputenv("ASSET_PREVIEW_SMALL_CACHE",link.toUtf8()); PreviewCache unsafe;
    unsafe.putThumbnail(key(1),thumb); unsafe.clear(); expect(unsafe.thumbnail(key(1)).isNull(),"symlink root refused");

    auto diskActual=[](const QString& dir) {
        qint64 total=0; int count=0;
        for (const auto& f:QDir(dir).entryInfoList({"v1-*.bin"},QDir::Files|QDir::NoSymLinks)) { total+=f.size(); ++count; }
        return std::pair<int,qint64>{count,total};
    };
    // Every admission must account for other writers and external deletions.
    {
        const auto dir=temp.path()+"/disk-shared";
        qputenv("ASSET_PREVIEW_SMALL_CACHE",dir.toUtf8());
        PreviewCache a,b;
        QImage tiny(4,4,QImage::Format_RGBA8888); tiny.fill(Qt::cyan);
        a.putThumbnail(key(12000),tiny,{PreviewCache::ThumbnailWidth,PreviewCache::ThumbnailHeight},false);
        b.putThumbnail(key(12001),tiny,{PreviewCache::ThumbnailWidth,PreviewCache::ThumbnailHeight},false);
        a.putThumbnail(key(12002),tiny,{PreviewCache::ThumbnailWidth,PreviewCache::ThumbnailHeight},false);
        const auto ma=a.metrics(); const auto ca=ma["diagnostics"].toObject()["counters"].toObject();
        expect(ma["disk_entries"].toInt()==3 && ca["small_disk.prune_scan"].toInteger()>=2,"second cache instance invalidated tracked disk state and forced rescan");
        expect(QFile::remove(dir+"/v1-"+key(12000)+".bin"),"external delete fixture");
        a.putThumbnail(key(12003),tiny,{PreviewCache::ThumbnailWidth,PreviewCache::ThumbnailHeight},false);
        const auto [actualCount,actualBytes]=diskActual(dir);
        const auto ma2=a.metrics();
        expect(actualCount==3 && ma2["disk_entries"].toInt()==3 && ma2["disk_bytes"].toInteger()==actualBytes,"external deletion reconciled disk accounting via rescan");
    }
    std::cout<<"Preview cache bounds, transfer, persistence, integrity, freshness and cleanup passed\n";
}
