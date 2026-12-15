#include "audio_waveform.h"
#include "platform_compat.h"
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#ifndef _WIN32
#include <sys/stat.h>
#endif
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/samplefmt.h>
}

namespace preview {
namespace {
struct Decode {
    std::stop_token stop;
    std::chrono::steady_clock::time_point deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
    AVFormatContext* input=avformat_alloc_context();
    AVCodecContext* codec=nullptr;
    AVPacket* packet=av_packet_alloc();
    AVFrame* frame=av_frame_alloc();
    bool interrupted() const { return stop.stop_requested() || std::chrono::steady_clock::now()>=deadline; }
    ~Decode() {
        av_frame_free(&frame); av_packet_free(&packet);
        avcodec_free_context(&codec); avformat_close_input(&input);
    }
};
template<class T> T loadValue(const uint8_t* bytes) {
    T value; std::memcpy(&value,bytes,sizeof value); return value;
}
template<class T> float normalizeInt(T value);
template<> float normalizeInt<uint8_t>(uint8_t value) { return float((double(value)-128)/128); }
template<> float normalizeInt<int16_t>(int16_t value) { return float(double(value)/32768); }
template<> float normalizeInt<int32_t>(int32_t value) { return float(double(value)/2147483648.); }
template<> float normalizeInt<int64_t>(int64_t value) { return float(std::clamp(double(value)/9223372036854775808.,-1.,1.)); }

// Integer normalization is monotonic, so reducing raw extrema over a contiguous
// bin span and normalizing once per span matches per-sample min/max bit-for-bit.
template<class T>
void reduceIntContiguous(const uint8_t* plane,int begin,int end,float& outMin,float& outMax) {
    const uint8_t* base=plane+size_t(begin)*sizeof(T);
    const int count=end-begin;
    T lo=loadValue<T>(base), hi=lo;
    for (int i=1;i<count;++i) {
        const T v=loadValue<T>(base+size_t(i)*sizeof(T));
        lo=std::min(lo,v); hi=std::max(hi,v);
    }
    outMin=std::min(outMin,normalizeInt(lo));
    outMax=std::max(outMax,normalizeInt(hi));
}

template<class T,int FixedChannels=0>
void reduceIntStereoPacked(const uint8_t* plane,int begin,int end,int channels,std::array<float,4>& bin) {
    const size_t stride=size_t(FixedChannels?FixedChannels:channels)*sizeof(T);
    const uint8_t* base=plane+size_t(begin)*stride;
    const int count=end-begin;
    T lo0=loadValue<T>(base), hi0=lo0;
    T lo1=loadValue<T>(base+sizeof(T)), hi1=lo1;
    for (int i=1;i<count;++i) {
        const uint8_t* p=base+size_t(i)*stride;
        const T l=loadValue<T>(p), r=loadValue<T>(p+sizeof(T));
        lo0=std::min(lo0,l); hi0=std::max(hi0,l);
        lo1=std::min(lo1,r); hi1=std::max(hi1,r);
    }
    bin[0]=std::min(bin[0],normalizeInt(lo0)); bin[1]=std::max(bin[1],normalizeInt(hi0));
    bin[2]=std::min(bin[2],normalizeInt(lo1)); bin[3]=std::max(bin[3],normalizeInt(hi1));
}

// Non-finite floats/doubles map to 0 (a no-op since bin mins <= 0 and maxes >= 0);
// clamping once per span is equivalent to per-sample clamping to [-1, 1].
template<class T>
void reduceFloatContiguous(const uint8_t* plane,int begin,int end,float& outMin,float& outMax) {
    const uint8_t* base=plane+size_t(begin)*sizeof(T);
    const int count=end-begin;
    T lo=T(outMin), hi=T(outMax);
    for (int i=0;i<count;++i) {
        const T raw=loadValue<T>(base+size_t(i)*sizeof(T));
        const T v=std::isfinite(raw)?raw:T(0);
        lo=std::min(lo,v); hi=std::max(hi,v);
    }
    outMin=float(std::clamp(lo,T(-1),T(1)));
    outMax=float(std::clamp(hi,T(-1),T(1)));
}

template<class T,int FixedChannels=0>
void reduceFloatStereoPacked(const uint8_t* plane,int begin,int end,int channels,std::array<float,4>& bin) {
    const size_t stride=size_t(FixedChannels?FixedChannels:channels)*sizeof(T);
    const uint8_t* base=plane+size_t(begin)*stride;
    const int count=end-begin;
    T lo0=T(bin[0]), hi0=T(bin[1]), lo1=T(bin[2]), hi1=T(bin[3]);
    for (int i=0;i<count;++i) {
        const uint8_t* p=base+size_t(i)*stride;
        const T rawL=loadValue<T>(p), rawR=loadValue<T>(p+sizeof(T));
        const T l=std::isfinite(rawL)?rawL:T(0), r=std::isfinite(rawR)?rawR:T(0);
        lo0=std::min(lo0,l); hi0=std::max(hi0,l);
        lo1=std::min(lo1,r); hi1=std::max(hi1,r);
    }
    bin[0]=float(std::clamp(lo0,T(-1),T(1))); bin[1]=float(std::clamp(hi0,T(-1),T(1)));
    bin[2]=float(std::clamp(lo1,T(-1),T(1))); bin[3]=float(std::clamp(hi1,T(-1),T(1)));
}

template<class T,bool Float> struct FormatTag {
    using Type=T;
    static constexpr bool isFloat=Float;
};

template<class T,bool IsFloat>
void reduceSpanTyped(const uint8_t* plane0,const uint8_t* plane1,bool planar,int channels,int begin,int end,std::array<float,4>& bin) {
    if (channels==1) {
        float lo=0, hi=0;
        if constexpr (IsFloat) reduceFloatContiguous<T>(plane0,begin,end,lo,hi);
        else reduceIntContiguous<T>(plane0,begin,end,lo,hi);
        bin[0]=std::min(bin[0],lo); bin[1]=std::max(bin[1],hi);
        bin[2]=std::min(bin[2],lo); bin[3]=std::max(bin[3],hi);
    } else if (planar) {
        if constexpr (IsFloat) {
            reduceFloatContiguous<T>(plane0,begin,end,bin[0],bin[1]);
            reduceFloatContiguous<T>(plane1,begin,end,bin[2],bin[3]);
        } else {
            reduceIntContiguous<T>(plane0,begin,end,bin[0],bin[1]);
            reduceIntContiguous<T>(plane1,begin,end,bin[2],bin[3]);
        }
    } else if (channels==2) {
        if constexpr (IsFloat) reduceFloatStereoPacked<T,2>(plane0,begin,end,2,bin);
        else reduceIntStereoPacked<T,2>(plane0,begin,end,2,bin);
    } else {
        if constexpr (IsFloat) reduceFloatStereoPacked<T>(plane0,begin,end,channels,bin);
        else reduceIntStereoPacked<T>(plane0,begin,end,channels,bin);
    }
}

template<class Fn>
bool forEachBinSpan(const Decode& d,double start,double sampleRate,double duration,int validBegin,int validEnd,
                    std::array<std::array<float,4>,AudioWaveform::binCount>& bins,Fn&& reduceSpan) {
    const auto binIndex=[&](int i) {
        return std::clamp(int((start+double(i)/sampleRate)/duration*AudioWaveform::binCount),0,AudioWaveform::binCount-1);
    };
    const int lastBin=binIndex(validEnd-1);
    int i=validBegin;
    int nextCheck=validBegin+4096;
    while (i<validEnd) {
        const int binIdx=binIndex(i);
        int segEnd=validEnd;
        if (binIdx<lastBin) {
            const double nextBinTime=double(binIdx+1)*duration/AudioWaveform::binCount;
            const double raw=std::ceil((nextBinTime-start)*sampleRate);
            segEnd=int(std::clamp(raw,double(i+1),double(validEnd)));
            while (segEnd>i+1 && binIndex(segEnd-1)>binIdx) --segEnd;
            while (segEnd<validEnd && binIndex(segEnd)<=binIdx) ++segEnd;
        }
        auto& bin=bins[binIdx];
        while (i<segEnd) {
            if (i>=nextCheck) {
                if (d.interrupted()) return false;
                nextCheck=i+4096;
            }
            const int chunkEnd=std::min(segEnd,nextCheck);
            reduceSpan(i,chunkEnd,bin);
            i=chunkEnd;
        }
    }
    return true;
}
}

std::shared_ptr<const AudioWaveform> decodeAudioWaveform(const QString& path,double duration,std::stop_token stop) {
    if (stop.stop_requested() || !std::isfinite(duration) || duration<=0 || duration>21600 || !QFileInfo(path).isFile()) return {};
    const auto local=QFile::encodeName(path);
#ifdef _WIN32
    const auto beforeStamp=preview::fileStamp(path);
    if (beforeStamp=="missing") return {};
#else
    struct stat before{},after{};
    if (::stat(local.constData(),&before)!=0 || !S_ISREG(before.st_mode)) return {};
#endif
    Decode d{stop};
    if (!d.input || !d.frame || !d.packet) return {};
    d.input->interrupt_callback={[](void* opaque) { return int(static_cast<Decode*>(opaque)->interrupted()); },&d};
    d.input->probesize=1024*1024;
    d.input->max_analyze_duration=2*AV_TIME_BASE;
    AVDictionary* options=nullptr;
    av_dict_set(&options,"protocol_whitelist","file",0);
    // Exclude playlists and reference demuxers. MOV external data references
    // remain disabled by FFmpeg's default enable_drefs=0.
    av_dict_set(&options,"format_whitelist","wav,mp3,flac,ogg,mov,matroska,webm,aac,aiff,asf,ape",0);
    const int opened=avformat_open_input(&d.input,local.constData(),nullptr,&options);
    av_dict_free(&options);
    if (opened<0 || d.interrupted() || avformat_find_stream_info(d.input,nullptr)<0) return {};
    const AVCodec* decoder=nullptr;
    const int index=av_find_best_stream(d.input,AVMEDIA_TYPE_AUDIO,-1,-1,&decoder,0);
    if (index<0 || !decoder) return {};
    auto* stream=d.input->streams[index];
    d.codec=avcodec_alloc_context3(decoder);
    if (!d.codec || avcodec_parameters_to_context(d.codec,stream->codecpar)<0) return {};
    d.codec->thread_count=1;
    d.codec->pkt_timebase=stream->time_base;
    if (avcodec_open2(d.codec,decoder,nullptr)<0) return {};
    auto result=std::make_shared<AudioWaveform>(); result->duration=duration;
    double nextTime=0;
    bool haveSamples=false;
    const auto receive=[&]() {
        while (!d.interrupted()) {
            const int status=avcodec_receive_frame(d.codec,d.frame);
            if (status==AVERROR(EAGAIN) || status==AVERROR_EOF) return true;
            if (status<0) return false;
            const auto& frame=*d.frame;
            const auto format=AVSampleFormat(frame.format);
            const int bytes=av_get_bytes_per_sample(format), channels=frame.ch_layout.nb_channels;
            if (bytes<=0 || channels<1 || channels>64 || frame.sample_rate<=0 || frame.nb_samples<0 || frame.nb_samples>1048576) return false;
            const bool planar=av_sample_fmt_is_planar(format);
            const auto packed=av_get_packed_sample_fmt(format);
            const int count=frame.nb_samples;
            const double sampleRate=double(frame.sample_rate);
            const double start=frame.best_effort_timestamp==AV_NOPTS_VALUE?nextTime:
                (double(frame.best_effort_timestamp)-(stream->start_time==AV_NOPTS_VALUE?0:double(stream->start_time)))*av_q2d(stream->time_base);
            if (count>0 && std::isfinite(start)) {
                const auto sampleTime=[&](int i) { return start+double(i)/sampleRate; };
                if (sampleTime(count-1)>=0 && sampleTime(0)<duration) {
                    int validBegin=0;
                    if (sampleTime(0)<0) {
                        validBegin=int(std::clamp(std::ceil(-start*sampleRate),0.,double(count)));
                        while (validBegin>0 && sampleTime(validBegin-1)>=0) --validBegin;
                        while (validBegin<count && sampleTime(validBegin)<0) ++validBegin;
                    }
                    int validEnd=count;
                    if (sampleTime(count-1)>=duration) {
                        validEnd=int(std::clamp(std::ceil((duration-start)*sampleRate),double(validBegin),double(count)));
                        while (validEnd>validBegin && sampleTime(validEnd-1)>=duration) --validEnd;
                        while (validEnd<count && sampleTime(validEnd)<duration) ++validEnd;
                    }
                    if (validBegin<validEnd) {
                        if (!frame.extended_data) return false;
                        const uint8_t* plane0=frame.extended_data[0];
                        const uint8_t* plane1=(planar && channels>1)?frame.extended_data[1]:plane0;
                        if (!plane0 || !plane1) return false;
                        const auto dispatch=[&](auto tag) {
                            using Tag=decltype(tag);
                            return forEachBinSpan(d,start,sampleRate,duration,validBegin,validEnd,result->bins,
                                [&](int b,int e,std::array<float,4>& bin) {
                                    reduceSpanTyped<typename Tag::Type,Tag::isFloat>(plane0,plane1,planar,channels,b,e,bin);
                                });
                        };
                        bool ok=true;
                        switch (packed) {
                        case AV_SAMPLE_FMT_U8: ok=dispatch(FormatTag<uint8_t,false>{}); break;
                        case AV_SAMPLE_FMT_S16: ok=dispatch(FormatTag<int16_t,false>{}); break;
                        case AV_SAMPLE_FMT_S32: ok=dispatch(FormatTag<int32_t,false>{}); break;
                        case AV_SAMPLE_FMT_S64: ok=dispatch(FormatTag<int64_t,false>{}); break;
                        case AV_SAMPLE_FMT_FLT: ok=dispatch(FormatTag<float,true>{}); break;
                        case AV_SAMPLE_FMT_DBL: ok=dispatch(FormatTag<double,true>{}); break;
                        default: break;
                        }
                        if (!ok) return false;
                        haveSamples=true;
                    }
                }
            }
            nextTime=start+double(count)/sampleRate;
            result->channels=std::min(channels,2);
            av_frame_unref(d.frame);
        }
        return false;
    };
    int status=0;
    while (!d.interrupted() && (status=av_read_frame(d.input,d.packet))>=0) {
        if (d.packet->stream_index==index) {
            if (avcodec_send_packet(d.codec,d.packet)<0 || !receive()) return {};
        }
        av_packet_unref(d.packet);
    }
    if (d.interrupted() || status!=AVERROR_EOF || avcodec_send_packet(d.codec,nullptr)<0 || !receive() || !haveSamples) return {};
    float peak=0;
    for (const auto& bin:result->bins)
        peak=std::max(peak,std::max(std::max(-bin[0],bin[1]),std::max(-bin[2],bin[3])));
    result->peak=peak;
#ifdef _WIN32
    if (preview::fileStamp(path)!=beforeStamp) return {};
#else
    if (::stat(local.constData(),&after)!=0 || before.st_dev!=after.st_dev || before.st_ino!=after.st_ino ||
        before.st_size!=after.st_size || before.st_mtim.tv_sec!=after.st_mtim.tv_sec || before.st_mtim.tv_nsec!=after.st_mtim.tv_nsec ||
        before.st_ctim.tv_sec!=after.st_ctim.tv_sec || before.st_ctim.tv_nsec!=after.st_ctim.tv_nsec) return {};
#endif
    return result;
}
}
