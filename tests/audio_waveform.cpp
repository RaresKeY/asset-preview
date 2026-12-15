#include "audio_waveform.h"
#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTextStream>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numbers>

namespace {
void require(bool value,const char* message) {
    if (!value) { QTextStream(stderr)<<message<<'\n'; std::exit(1); }
}
template<class T> void append(QByteArray& data,T value) {
    const auto encoded=qToLittleEndian(value); data.append(reinterpret_cast<const char*>(&encoded),sizeof encoded);
}
void writeWav(const QString& path,uint16_t formatTag,int channels,int rate,uint16_t bitsPerSample,const QByteArray& pcm) {
    const uint16_t blockAlign=uint16_t(channels*(bitsPerSample/8));
    QByteArray data("RIFF"); append<uint32_t>(data,uint32_t(36+pcm.size())); data.append("WAVEfmt ");
    append<uint32_t>(data,16); append<uint16_t>(data,formatTag); append<uint16_t>(data,uint16_t(channels));
    append<uint32_t>(data,uint32_t(rate)); append<uint32_t>(data,uint32_t(rate)*blockAlign);
    append<uint16_t>(data,blockAlign); append<uint16_t>(data,bitsPerSample);
    data.append("data"); append<uint32_t>(data,uint32_t(pcm.size())); data+=pcm;
    QFile file(path); require(file.open(QIODevice::WriteOnly),"Cannot create audio fixture"); require(file.write(data)==data.size(),"Cannot write audio fixture");
}
void fixture(const QString& path,int channels) {
    constexpr int rate=48000;
    QByteArray pcm;
    for (int i=0;i<rate;++i) for (int ch=0;ch<channels;++ch) {
        const double t=double(i)/rate;
        const bool active=ch==0?(t>=.2 && t<.4):(t>=.6 && t<.8);
        append<int16_t>(pcm,active?int16_t(16384*std::sin(2*std::numbers::pi*400*t)):0);
    }
    writeWav(path,1,channels,rate,16,pcm);
}
void checkInvariants(const preview::AudioWaveform& wave) {
    require(wave.channels==1 || wave.channels==2,"Unexpected output channel count");
    require(std::isfinite(wave.peak) && wave.peak>=0.f && wave.peak<=1.f,"Peak out of bounds");
    float maxBin=0.f;
    for (const auto& bin:wave.bins) {
        for (float v:bin) require(std::isfinite(v),"Non-finite bin value");
        require(bin[0]>=-1.f && bin[0]<=0.f && bin[1]>=0.f && bin[1]<=1.f,"Left bin bounds violated");
        require(bin[2]>=-1.f && bin[2]<=0.f && bin[3]>=0.f && bin[3]<=1.f,"Right bin bounds violated");
        maxBin=std::max(maxBin,std::max(std::max(-bin[0],bin[1]),std::max(-bin[2],bin[3])));
    }
    require(wave.peak==maxBin,"Global peak mismatches bin extrema");
}
float amplitude(const preview::AudioWaveform& wave,double at,int channel) {
    const auto& bin=wave.bins[int(at*wave.binCount)]; return std::max(-bin[channel*2],bin[channel*2+1]);
}
void checkStereo(const QString& path) {
    const auto wave=preview::decodeAudioWaveform(path,1,{});
    require(bool(wave),"Waveform decode failed"); require(wave->channels==2,"Lost stereo channels");
    checkInvariants(*wave);
    require(amplitude(*wave,.1,0)<.02 && amplitude(*wave,.9,1)<.02,"Silence moved on timeline");
    require(amplitude(*wave,.3,0)>.3 && amplitude(*wave,.3,1)<.02,"Left channel is missing or leaks");
    require(amplitude(*wave,.7,1)>.3 && amplitude(*wave,.7,0)<.02,"Right channel is missing or leaks");
}
void checkBehavioralLaws(const QTemporaryDir& directory) {
    constexpr int rate=48000;
    // 1. U8 stereo: monotonic mapping (0 -> -1, 128 -> 0, 255 -> 127/128) and polarity preservation.
    {
        QByteArray pcm(rate*2,char(128));
        auto* p=reinterpret_cast<uint8_t*>(pcm.data());
        p[0*2+0]=0; p[0*2+1]=255;       // bin 0: L=-1, R=+127/128
        p[24000*2+0]=192; p[24000*2+1]=64; // bin 1024: L=+0.5 only, R=-0.5 only
        const auto path=directory.filePath("u8_laws.wav");
        writeWav(path,1,2,rate,8,pcm);
        const auto w=preview::decodeAudioWaveform(path,1,{});
        require(bool(w),"U8 decode failed"); checkInvariants(*w);
        require(w->bins[0][0]==-1.f && w->bins[0][1]==0.f,"U8 min mismatch");
        require(w->bins[0][2]==0.f && std::abs(w->bins[0][3]-127.f/128.f)<1e-6f,"U8 max mismatch");
        require(w->bins[1024][0]==0.f && w->bins[1024][1]==0.5f,"Positive-only bin min must stay 0");
        require(w->bins[1024][2]==-0.5f && w->bins[1024][3]==0.f,"Negative-only bin max must stay 0");
    }
    // 2. S32 stereo: full-range integer extrema.
    {
        QByteArray pcm(rate*2*4,0);
        auto* p=reinterpret_cast<int32_t*>(pcm.data());
        p[100*2+0]=std::numeric_limits<int32_t>::min();
        p[100*2+1]=std::numeric_limits<int32_t>::max();
        p[24000*2+0]=int32_t(1073741824); // +0.5
        const auto path=directory.filePath("s32_laws.wav");
        writeWav(path,1,2,rate,32,pcm);
        const auto w=preview::decodeAudioWaveform(path,1,{});
        require(bool(w),"S32 decode failed"); checkInvariants(*w);
        const int b100=int((100.0/rate)*preview::AudioWaveform::binCount);
        require(w->bins[b100][0]==-1.f && w->bins[b100][3]==1.f,"S32 extrema mismatch");
        require(w->bins[1024][1]==0.5f && w->bins[1024][3]==0.f,"S32 channel isolation failed");
    }
    // 3. F32 stereo: non-finite sanitization without poisoning finite extrema, clamping,
    //    exact bin-boundary placement, and strict tail exclusion at at >= duration.
    {
        constexpr int totalSamples=rate+rate/5; // 1.2s, decoded with duration=1.0s
        QByteArray pcm(totalSamples*2*4,0);
        auto* p=reinterpret_cast<float*>(pcm.data());
        // Bin 0: mix finite values with NaN, +Inf, -Inf, -0.0f.
        p[0*2+0]=std::numeric_limits<float>::quiet_NaN();
        p[1*2+0]=std::numeric_limits<float>::infinity();
        p[2*2+0]=-std::numeric_limits<float>::infinity();
        p[3*2+0]=0.5f;
        p[4*2+0]=-0.4f;
        p[5*2+0]=-0.0f;
        // Bin 10: out-of-range finite values clamp to [-1, 1]; bin 20: only non-finite stays 0.
        const int idxClamp=int(10.5*rate/preview::AudioWaveform::binCount);
        p[idxClamp*2+0]=-2.5f; p[idxClamp*2+1]=3.5f;
        const int idxNonFinite=int(20.5*rate/preview::AudioWaveform::binCount);
        p[idxNonFinite*2+0]=std::numeric_limits<float>::infinity();
        p[idxNonFinite*2+1]=std::numeric_limits<float>::quiet_NaN();
        // Exact boundary between bin 511 and bin 512 (512/2048 = 0.25s = sample 12000).
        // Sample 11999 -> bin 511 (left), sample 12000 -> bin 512 (right).
        p[11999*2+0]=0.75f;
        p[12000*2+1]=-0.75f;
        // Tail samples at t >= 1.0s must be ignored.
        p[rate*2+0]=1.0f; p[(rate+100)*2+1]=-1.0f;
        const auto path=directory.filePath("f32_laws.wav");
        writeWav(path,3,2,rate,32,pcm);
        const auto w=preview::decodeAudioWaveform(path,1,{});
        require(bool(w),"F32 laws decode failed"); checkInvariants(*w);
        require(w->bins[0][0]==-0.4f && w->bins[0][1]==0.5f,"Non-finite samples poisoned finite extrema");
        require(w->bins[10][0]==-1.f && w->bins[10][3]==1.f,"Finite out-of-range floats were not clamped");
        require(w->bins[20][0]==0.f && w->bins[20][1]==0.f && w->bins[20][2]==0.f && w->bins[20][3]==0.f,"Non-finite-only bin must stay 0");
        require(w->bins[511][1]==0.75f && w->bins[511][2]==0.f && w->bins[511][3]==0.f,"Boundary sample drifted out of bin 511");
        require(w->bins[512][0]==0.f && w->bins[512][1]==0.f && w->bins[512][2]==-0.75f,"Boundary sample drifted out of bin 512");
        require(w->bins[2047][0]==0.f && w->bins[2047][1]==0.f && w->bins[2047][2]==0.f && w->bins[2047][3]==0.f,"Samples at >= duration leaked into last bin");
        // Verify peak with another clip whose tail exceeds in-range peak.
        QByteArray tailPcm(totalSamples*2*4,0);
        auto* tp=reinterpret_cast<float*>(tailPcm.data());
        tp[1000*2+0]=0.25f; tp[(rate+50)*2+0]=1.0f;
        const auto tailPath=directory.filePath("f32_tail.wav");
        writeWav(tailPath,3,2,rate,32,tailPcm);
        const auto tw=preview::decodeAudioWaveform(tailPath,1,{});
        require(bool(tw),"F32 tail decode failed"); checkInvariants(*tw);
        require(tw->peak==0.25f,"Tail samples beyond duration affected peak");
    }
    // 4. F64 stereo: double sanitization and clamping.
    {
        QByteArray pcm(rate*2*8,0);
        auto* p=reinterpret_cast<double*>(pcm.data());
        p[0*2+0]=std::numeric_limits<double>::quiet_NaN();
        p[1*2+0]=std::numeric_limits<double>::infinity();
        p[2*2+0]=-0.375;
        p[3*2+0]=0.625;
        p[24000*2+1]=2.0;
        const auto path=directory.filePath("f64_laws.wav");
        writeWav(path,3,2,rate,64,pcm);
        const auto w=preview::decodeAudioWaveform(path,1,{});
        require(bool(w),"F64 laws decode failed"); checkInvariants(*w);
        require(w->bins[0][0]==-0.375f && w->bins[0][1]==0.625f,"F64 non-finite/extrema mismatch");
        require(w->bins[1024][3]==1.f && w->bins[1024][1]==0.f,"F64 clamping or isolation mismatch");
    }
    // 5. Multichannel (>2 ch) S16: channels 2..3 must not leak into bins or peak.
    {
        QByteArray pcm(rate*4*2,0);
        auto* p=reinterpret_cast<int16_t*>(pcm.data());
        for (int i=0;i<rate;++i) {
            p[i*4+2]=32767;
            p[i*4+3]=-32768;
        }
        p[12000*4+0]=8192;   // +0.25 on ch 0
        p[36000*4+1]=-16384; // -0.5 on ch 1
        const auto path=directory.filePath("4ch_s16.wav");
        writeWav(path,1,4,rate,16,pcm);
        const auto w=preview::decodeAudioWaveform(path,1,{});
        require(bool(w),"4ch decode failed"); checkInvariants(*w);
        require(w->channels==2,"4ch must report 2 waveform channels");
        require(w->peak==0.5f,"Channels >= 2 leaked into peak");
        require(w->bins[512][1]==0.25f && w->bins[1536][2]==-0.5f,"First two channels lost in 4ch packed layout");
    }
    // 6. Sparse sub-bin clip (more bins than samples): 240 samples across 2048 bins (duration=0.005s).
    {
        constexpr int samples=240;
        QByteArray pcm(samples*2*2,0);
        auto* p=reinterpret_cast<int16_t*>(pcm.data());
        p[120*2+0]=16384; // exact midpoint -> bin 1024
        const auto path=directory.filePath("sparse_short.wav");
        writeWav(path,1,2,rate,16,pcm);
        const auto w=preview::decodeAudioWaveform(path,0.005,{});
        require(bool(w),"Sparse short clip decode failed"); checkInvariants(*w);
        require(w->bins[1024][1]==0.5f && w->peak==0.5f,"Sparse short clip bin placement mismatch");
    }
}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv); QTemporaryDir directory;
    const auto stereo=directory.filePath("stereo.wav"), mono=directory.filePath("mono.wav");
    fixture(stereo,2); fixture(mono,1); checkStereo(stereo);
    const auto wave=preview::decodeAudioWaveform(mono,1,{});
    require(wave && wave->channels==1,"Mono decode failed");
    checkInvariants(*wave);
    for (const auto& bin:wave->bins) require(bin[0]==bin[2] && bin[1]==bin[3],"Mono is not duplicated");
    checkBehavioralLaws(directory);
    std::stop_source cancelled; cancelled.request_stop();
    require(!preview::decodeAudioWaveform(stereo,1,cancelled.get_token()),"Cancelled decode returned data");
    require(!preview::decodeAudioWaveform(stereo,0,{}),"Unknown duration is accepted");
    require(!preview::decodeAudioWaveform(stereo,21601,{}),"Duration cap is ignored");
    require(!preview::decodeAudioWaveform(directory.path(),1,{}),"Directory accepted as audio");
    const auto broken=directory.filePath("broken.wav");
    { QFile file(broken); require(file.open(QIODevice::WriteOnly),"Cannot create invalid fixture"); file.write("unfinished"); }
    require(!preview::decodeAudioWaveform(broken,1,{}),"Broken file returned a waveform");
    for (const auto& extension:{"mp3","flac","ogg","opus","m4a"}) {
        const auto target=directory.filePath(QString("encoded.")+extension);
        QProcess encoder; encoder.start("ffmpeg",{"-nostdin","-loglevel","error","-y","-i",stereo,target});
        require(encoder.waitForFinished(15000) && encoder.exitCode()==0,"Cannot encode compressed fixture");
        checkStereo(target);
    }
    const auto floating=directory.filePath("floating.wav");
    QProcess encoder; encoder.start("ffmpeg",{"-nostdin","-loglevel","error","-y","-i",stereo,"-c:a","pcm_f32le",floating});
    require(encoder.waitForFinished(15000) && encoder.exitCode()==0,"Cannot encode float fixture"); checkStereo(floating);
    QTextStream(stdout)<<"Waveform PCM, stereo timing, mono, compressed formats and cancellation checks passed\n";
}
