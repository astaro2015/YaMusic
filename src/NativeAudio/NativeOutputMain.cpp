// Separate process: driver initialization, FFmpeg and exclusive device lifetime
// cannot hang the main application's GUI. No URLs or credentials are accepted.
#include "PcmRing.h"
#include "ExclusiveOptions.h"
#include "WasapiFormat.h"
#include "LocalPcm.h"
#include "LevelMeter.h"
#include "../Player/EndpointVolume.h"
#include <array>
#include <numbers>
#include "NativeLifecycle.h"
#include <utility>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHash>
#include <QElapsedTimer>
#include <QCryptographicHash>
#include <QByteArrayView>
#include <QStringList>
#include <QThread>
#include <portaudio.h>
#include <pa_win_wasapi.h>
#include <windows.h>
#include <mmdeviceapi.h>
static_assert(paWASAPI == 13, "Persisted WASAPI output ID must match PlayerService");
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/mem.h>
#include <libavutil/mathematics.h>
#include <libavutil/avutil.h>
#include <libavutil/dict.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>
}
#include <memory>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <cmath>
#include <stdexcept>
#include <cerrno>
#include <string>

namespace {
void report(QJsonObject obj) {
    const QByteArray line=QJsonDocument(obj).toJson(QJsonDocument::Compact)+'\n';
    std::fwrite(line.constData(),1,size_t(line.size()),stdout); std::fflush(stdout);
}
[[noreturn]] void fail(const QString &s) { throw std::runtime_error(s.toUtf8().constData()); }
QString paErrorDetails(PaError e) {
    QString text=QString("%1 (%2)").arg(int(e)).arg(QString::fromUtf8(Pa_GetErrorText(e)));
    // Host error information is guaranteed valid only for this PA error.
    if(e==paUnanticipatedHostError){
        if(const auto *host=Pa_GetLastHostErrorInfo()){
            text+=QString(" host=%1 code=0x%2 %3").arg(int(host->hostApiType))
                .arg(qulonglong(uint32_t(host->errorCode)),8,16,QLatin1Char('0'))
                .arg(QString::fromUtf8(host->errorText ? host->errorText : "").left(80));
        }
    }
    return text;
}
void paCheck(PaError e) { if(e!=paNoError) fail(paErrorDetails(e)); }
QString sampleFormatName(PaSampleFormat f) {
    if(f==paInt16)return "S16";
    if(f==paInt24)return "S24";
    if(f==paInt32)return "S32";
    if(f==paCustomFormat)return "S24-in-32";
    if(f==paFloat32)return "F32";
    return "unknown";
}
void avCheck(int e, const char *context) { if(e<0) { char b[AV_ERROR_MAX_STRING_SIZE]{}; av_strerror(e,b,sizeof b); fail(QString::fromLatin1(context)+": "+QString::fromUtf8(b)); } }
struct PortAudio : NativeAudio::NonCopyable { PortAudio(){paCheck(Pa_Initialize());} ~PortAudio(){const auto e=Pa_Terminate();if(e!=paNoError)std::fprintf(stderr,"PortAudio terminate: %d\n",int(e));} };
struct Device { QString id,title; PaDeviceIndex index; PaHostApiTypeId host; };
QString endpointId(const Device &d) {
    if(d.host!=paWASAPI) return {};
    void *raw=nullptr;
    if(PaWasapi_GetIMMDevice(d.index,&raw)!=paNoError || !raw) return {};
    // PortAudio owns the IMMDevice. GetId returns a CoTaskMemFree-owned string.
    LPWSTR id=nullptr;
    const HRESULT hr=static_cast<IMMDevice*>(raw)->GetId(&id);
    const QString result=SUCCEEDED(hr)&&id ? QString::fromWCharArray(id) : QString();
    if(id)CoTaskMemFree(id);
    return result;
}
QList<Device> devices(QStringList *ambiguous = nullptr) {
    QList<Device> result; QHash<QString,int> totals;
    const auto count=Pa_GetDeviceCount(); if(count<0) paCheck(count);
    for(int i=0;i<count;++i){
        const auto *d=Pa_GetDeviceInfo(i);if(!d||d->maxOutputChannels<1)continue;
        const auto *h=Pa_GetHostApiInfo(d->hostApi);if(!h||(h->type!=paWASAPI&&h->type!=paASIO))continue;
        ++totals[QString::number(h->type)+":"+QString::fromLatin1(QString::fromUtf8(d->name).toUtf8().toHex())];
    }
    for(int i=0;i<count;++i) {
        const auto *d=Pa_GetDeviceInfo(i); if(!d || d->maxOutputChannels<1) continue;
        const auto *h=Pa_GetHostApiInfo(d->hostApi); if(!h || (h->type!=paWASAPI && h->type!=paASIO)) continue;
        const QString name=QString::fromUtf8(d->name), mode=h->type==paASIO?"ASIO":"WASAPI Exclusive";
        const QString key=QString::number(h->type)+":"+QString::fromLatin1(name.toUtf8().toHex());
        // The helper is restarted for each track. Ordinals are not persistent
        // identifiers. Refuse ambiguous names rather than opening a wrong DAC.
        if (totals[key] != 1) {
            if (ambiguous && !ambiguous->contains(mode+" — "+name)) ambiguous->append(mode+" — "+name);
            continue;
        }
        result.append(Device{"native:"+key+":1:1",mode+" — "+name,i,h->type});
    }
    return result;
}
int readPacket(void *opaque,uint8_t *buf,int size) {
    auto &file=*static_cast<QFile*>(opaque); auto n=file.read(reinterpret_cast<char*>(buf),size);
    return n<0?AVERROR(EIO):n==0?AVERROR_EOF:int(n);
}
int64_t seekPacket(void *opaque,int64_t offset,int whence) {
    auto &file=*static_cast<QFile*>(opaque);
    if(whence & AVSEEK_SIZE) return file.size();
    whence &= ~AVSEEK_FORCE; qint64 base=0;
    if(whence==SEEK_CUR) base=file.pos(); else if(whence==SEEK_END) base=file.size(); else if(whence!=SEEK_SET) return AVERROR(EINVAL);
    if(offset< -base || offset>file.size()-base || !file.seek(base+offset)) return AVERROR(EINVAL);
    return file.pos();
}
struct Input : NativeAudio::NonCopyable {
    QFile file; AVIOContext *io=nullptr; AVFormatContext *fmt=nullptr; AVCodecContext *codec=nullptr;
    explicit Input(const QString &path):file(path){}
    ~Input(){avcodec_free_context(&codec); if(fmt) avformat_close_input(&fmt); if(io){av_freep(&io->buffer); avio_context_free(&io);} }
    int open(){
        if(!file.open(QIODevice::ReadOnly)) fail("Cannot open local audio file");
        auto *buffer=static_cast<unsigned char*>(av_malloc(65536)); if(!buffer) fail("AVIO allocation failed");
        io=avio_alloc_context(buffer,65536,0,&file,readPacket,nullptr,seekPacket); if(!io){av_free(buffer); fail("AVIO allocation failed");}
        fmt=avformat_alloc_context(); if(!fmt) fail("Format allocation failed"); fmt->pb=io; fmt->flags|=AVFMT_FLAG_CUSTOM_IO;
        struct Options : NativeAudio::NonCopyable { AVDictionary *p=nullptr; ~Options(){av_dict_free(&p);} } options;
        avCheck(av_dict_set(&options.p,"format_whitelist","flac,mov,mp4,m4a,3gp,3g2,mj2,mp3,aac,ogg,wav,matroska,webm,ape,wv",0),"Format whitelist");
        avCheck(av_dict_set(&options.p,"protocol_whitelist","file",0),"Protocol whitelist");
        avCheck(avformat_open_input(&fmt,nullptr,nullptr,&options.p),"Open audio");
        avCheck(avformat_find_stream_info(fmt,nullptr),"Read audio format");
        const AVCodec *dec=nullptr; int index=av_find_best_stream(fmt,AVMEDIA_TYPE_AUDIO,-1,-1,&dec,0); avCheck(index,"Audio stream");
        codec=avcodec_alloc_context3(dec); if(!codec) fail("Decoder allocation failed");
        avCheck(avcodec_parameters_to_context(codec,fmt->streams[index]->codecpar),"Decoder parameters");
        avCheck(avcodec_open2(codec,dec,nullptr),"Open decoder"); return index;
    }
};
struct Output : NativeAudio::NonCopyable {
    std::unique_ptr<NativeAudio::PcmRing> ring; PaStream *stream=nullptr;
    std::atomic<bool> eof{false}; std::atomic<uint64_t> underrun{0},hostUnderflow{0};
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    AudioMeter::Mailbox meter;
    AudioMeter::Envelope meterEnvelope; // callback thread only
    std::uint64_t meterTokenSeen=0;
    std::array<HANDLE,3> meterEvents{}; // borrowed from main, outlive this stream
    void refreshMeter() noexcept {
        int selected=-1;
        if(music)for(int i=0;i<3;++i){
            if(meterEvents[i] && WaitForSingleObject(meterEvents[i],0)==WAIT_OBJECT_0){
                if(selected>=0){selected=-1;break;} // inconsistent transition: fail closed
                selected=i;
            }
        }
        meter.select(selected);
    }
    int rate=0,channels=0,bytes=0,validBits=0; bool started=false; bool music=true; qint64 startMs=0, sourceDurationMs=0;
    bool testOnly=false, floatFormat=false; bool exactLosslessInteger=false; QString mode;
    uint64_t checkedFrames=0;
    size_t prefillFrames=0,capacityFrames=0; double outputLatencyMs=-1;
    QCryptographicHash decodedHash{QCryptographicHash::Sha256};
    QElapsedTimer clock, playbackElapsed; PaWasapiStreamInfo wasapi{};
    NativeAudio::ExclusiveOptions options;
    int actualRate=0,actualBits=0,actualValid=0,actualChannels=0,actualTag=0,formatResult=0;
    unsigned int hostFrames=0;
    void inspectWasapi(){
        actualRate=actualBits=actualValid=actualChannels=actualTag=0;hostFrames=0;
        std::array<unsigned char,64> raw{};
        formatResult=PaWasapi_GetDeviceCurrentFormat(stream,raw.data(),unsigned(raw.size()),1);
        if(formatResult>0 && size_t(formatResult)<=raw.size()){
            if(const auto f=NativeAudio::parseWasapiFormat(std::span(raw).first(size_t(formatResult)))){
                actualTag=f->tag;actualChannels=f->channels;actualRate=f->rate;actualBits=f->container;actualValid=f->valid;
            }
        }
        if(PaWasapi_GetFramesPerHostBuffer(stream,nullptr,&hostFrames)!=paNoError)hostFrames=0;
    }
    void closeStream() noexcept {
        if (!stream) return;
        const auto close = Pa_CloseStream(stream);
        if (close != paNoError) {
            // Driver callback lifetime is no longer provable. Do not destroy
            // its owner/ring or terminate PortAudio; terminate this isolated helper.
            std::fprintf(stderr, "PortAudio close failed: %d\n", int(close));
            std::fflush(stderr); std::_Exit(EXIT_FAILURE);
        }
        stream = nullptr;
    }
    ~Output(){ if(stream){const auto abort=Pa_AbortStream(stream);if(abort!=paNoError&&abort!=paStreamIsStopped)std::fprintf(stderr,"PortAudio abort: %d\n",int(abort));closeStream();} }
    static int callback(const void*,void *out,unsigned long frames,const PaStreamCallbackTimeInfo*,PaStreamCallbackFlags flags,void *opaque){
        auto &s=*static_cast<Output*>(opaque);
        if(!out) return paAbort;
        // PortAudio guarantees an interleaved output buffer of frames * frameBytes.
        const size_t frameBytes=size_t(s.channels)*s.bytes;
        if(!frameBytes || frames>SIZE_MAX/frameBytes || !s.ring) return paAbort;
        const auto result=s.ring->pull(std::span(static_cast<unsigned char*>(out),size_t(frames)*frameBytes),frames);
        if(!result) return paAbort;
        const auto meterToken=s.meter.token();
        if(AudioMeter::Mailbox::enabled(meterToken) && *result>0){
            const auto format=s.floatFormat?AudioMeter::Format::F32:s.bytes==2?AudioMeter::Format::S16:s.bytes==3?AudioMeter::Format::S24:AudioMeter::Format::S32;
            if(s.meterTokenSeen!=meterToken){s.meterEnvelope.reset();s.meterTokenSeen=meterToken;}
            s.meter.publishLatest(meterToken,s.meterEnvelope.update(std::span(static_cast<const unsigned char*>(out),*result*frameBytes),unsigned(s.channels),format,unsigned(s.rate),static_cast<AudioMeter::Mode>(AudioMeter::Mailbox::modeOf(meterToken))));
        }
        const bool ended=s.eof.load(std::memory_order_acquire);
        const auto status=NativeAudio::classifyPull(frames,*result,ended,ended ? s.ring->available() : 0);
        if(status.missingFrames) s.underrun.fetch_add(status.missingFrames,std::memory_order_relaxed);
        if(flags & paOutputUnderflow) s.hostUnderflow.fetch_add(1,std::memory_order_relaxed);
        return status.complete ? paComplete : paContinue;
    }
    bool open(const Device &dev,int r,int ch,const QList<PaSampleFormat> &formats){
        rate=r;channels=ch;mode=dev.host==paASIO?"ASIO":"WASAPI Exclusive"; const auto *d=Pa_GetDeviceInfo(dev.index); if(!d || ch>d->maxOutputChannels) fail("Channel count unsupported");
        PaStreamParameters p{}; p.device=dev.index;p.channelCount=ch;p.suggestedLatency=d->defaultHighOutputLatency;
        if(dev.host==paWASAPI){wasapi.size=sizeof wasapi;wasapi.hostApiType=paWASAPI;wasapi.version=1;wasapi.flags=paWinWasapiExclusive|paWinWasapiExplicitSampleFormat;if(options.polling)wasapi.flags|=paWinWasapiPolling;if(options.latency)p.suggestedLatency=options.latency/1000.0;p.hostApiSpecificStreamInfo=&wasapi;}
        QStringList attempts;
        for(auto format:formats){
            // paCustomFormat is a WASAPI-specific 24-valid-bit / 32-bit I/O
            // container; Pa_GetSampleSize does not describe this extension.
            if(format==paCustomFormat && dev.host!=paWASAPI)continue;
            const auto label=sampleFormatName(format);
            p.sampleFormat=format;
            const auto probe=Pa_IsFormatSupported(nullptr,&p,r);
            if(probe!=paFormatIsSupported){attempts.append(label+" probe: "+paErrorDetails(probe));continue;}
            bytes=Pa_GetSampleSize(format==paCustomFormat?paInt32:format);
            if(bytes<=0){attempts.append(label+" size: "+paErrorDetails(bytes));continue;}
            validBits=format==paCustomFormat?24:bytes*8;
            const auto plan=NativeAudio::bufferPlan(r,dev.host==paWASAPI && music);
            capacityFrames=plan.capacityFrames;prefillFrames=plan.prefillFrames;
            ring=std::make_unique<NativeAudio::PcmRing>(capacityFrames,size_t(ch)*bytes);
            const auto e=Pa_OpenStream(&stream,nullptr,&p,r,paFramesPerBufferUnspecified,paDitherOff|(format==paFloat32?0:paClipOff),callback,this);
            if(e!=paNoError){attempts.append(label+" open: "+paErrorDetails(e));stream=nullptr;ring.reset();continue;}
            const auto *info=Pa_GetStreamInfo(stream);
            if(!info || !std::isfinite(info->sampleRate) || std::abs(info->sampleRate-r)>0.01){attempts.append(label+" opened: invalid rate");closeStream();continue;}
            outputLatencyMs=std::isfinite(info->outputLatency) && info->outputLatency>=0 && info->outputLatency<=60 ? info->outputLatency*1000 : -1;
            floatFormat=format==paFloat32;
            if(dev.host==paWASAPI){inspectWasapi();
                // Reject an explicitly different rate/layout/type or loss of requested precision.
                if(formatResult>=0 && (actualRate!=r || actualChannels!=ch || actualTag!=(floatFormat?3:1) || actualValid<validBits || actualValid>actualBits)){
                    attempts.append(label+QString(" host format mismatch: %1 Hz/%2 ch/%3-in-%4 tag=%5").arg(actualRate).arg(actualChannels).arg(actualValid).arg(actualBits).arg(actualTag));closeStream();continue;
                }}
            return floatFormat;
        }
        fail(QString("%1 %2 Hz/%3 ch: %4").arg(mode).arg(r).arg(ch).arg(attempts.join("; ")));
    }
    void start(){ if(started)return;refreshMeter();const auto initialFrames=ring->available();const auto e=Pa_StartStream(stream);if(e!=paNoError)fail(QString("Start %1 Hz / %2 ch / %3-in-%4 bits: ").arg(rate).arg(channels).arg(validBits).arg(bytes*8)+paErrorDetails(e));started=true;clock.start();playbackElapsed.start();if(music)report({{"event","started"},{"durationMs",double(sourceDurationMs)},{"rate",rate},{"channels",channels},{"containerBits",bytes*8},{"requestedValidBits",validBits},{"exactLosslessInteger",exactLosslessInteger},{"format",floatFormat?"float":"integer"},{"mode",mode},{"driverLatencyMs",outputLatencyMs},{"ringFrames",double(capacityFrames)},{"prefillFrames",double(initialFrames)},{"requestedTiming",options.polling?"polling":"event"},{"requestedLatencyMs",options.latency},{"actualRate",actualRate},{"actualChannels",actualChannels},{"actualContainerBits",actualBits},{"actualValidBits",actualValid},{"actualTag",actualTag},{"formatQueryResult",formatResult},{"hostBufferFrames",double(hostFrames)}}); }
    void progress(bool force=false){
        if(!started||!music)return;
        if(force||clock.elapsed()>=100){
            clock.restart();refreshMeter();
            QJsonObject position{{"event","position"},{"ms",double(startMs+qint64(ring->consumed()*1000/uint64_t(rate)))},{"underrun",double(underrun.load())},{"hostEvents",double(hostUnderflow.load())},{"elapsedMs",double(playbackElapsed.elapsed())},{"consumedFrames",double(ring->consumed())}};
            if(AudioMeter::Mailbox::enabled(meter.token())) {
                const auto packed=meter.take();
                if(packed&AudioMeter::valid){const auto level=AudioMeter::unpack(packed);position.insert("meterValid",true);position.insert("meterMode",AudioMeter::Mailbox::modeOf(meter.token()));position.insert("meterL",double(level.left));position.insert("meterR",double(level.right));}
            }
            report(position);
        }
    }
    void push(std::span<const unsigned char> buffer,size_t frames){
        const size_t frameBytes=size_t(channels)*bytes;
        if(!frameBytes || frames>buffer.size()/frameBytes)fail("Invalid PCM buffer length");
        const auto *p=buffer.data();
        if(testOnly){decodedHash.addData(QByteArrayView(reinterpret_cast<const char*>(p),qsizetype(frames*size_t(channels)*bytes)));checkedFrames+=frames;return;}
        while(frames){auto result=ring->push(buffer,frames); if(!result)fail("Invalid PCM ring input");
            const auto n=*result; buffer=buffer.subspan(n*frameBytes); frames-=n;
            if(!started && ring->available()>=prefillFrames) start();
            if(started){auto a=Pa_IsStreamActive(stream);if(a<0)paCheck(a);if(a==0)fail("Audio driver stopped unexpectedly");progress();}
            if(!n)Pa_Sleep(2);
        }
    }
    void finish(){
        if(testOnly){if(!checkedFrames)fail("No decoded PCM");report({{"event","decoded_hash"},{"rate",rate},{"channels",channels},{"frames",double(checkedFrames)},{"sha256",QString::fromLatin1(decodedHash.result().toHex())}});return;}
        if(!ring->available()&&!started)fail("No decoded PCM");eof.store(true,std::memory_order_release);start();
        while(true){auto a=Pa_IsStreamActive(stream);if(a<0)paCheck(a);if(!a)break;progress();Pa_Sleep(10);}
        progress(true);if(music)report({{"event","underrun"},{"frames",double(underrun.load())},{"hostEvents",double(hostUnderflow.load())}});
        closeStream();
    }
};
struct Swr : NativeAudio::NonCopyable { SwrContext *p=nullptr; ~Swr(){swr_free(&p);} };
struct Frame : NativeAudio::NonCopyable { AVFrame *p=av_frame_alloc(); ~Frame(){av_frame_free(&p);} };
struct Packet : NativeAudio::NonCopyable { AVPacket *p=av_packet_alloc(); ~Packet(){av_packet_free(&p);} };
void playFile(const Device &dev,const QString &path,qint64 seekMs,bool music,int checkWidth=0,NativeAudio::ExclusiveOptions options={},qint64 cueStart=-1,qint64 cueEnd=-1,std::array<HANDLE,3> meterEvents={}){
    auto in=std::make_unique<Input>(path);int index=in->open(); auto *c=in->codec;
    bool timestampSeek=false;
    // Seek to a point before the target, then trim decoded frames by PTS.
    // A failed demuxer seek reopens the input (its cursor is unspecified).
    // Keep the established online seek path; new exact local formats use
    // sequential decoding until their timestamp behavior has been tested.
    const bool newExactCodec=c->codec_id==AV_CODEC_ID_APE || c->codec_id==AV_CODEC_ID_ALAC || c->codec_id==AV_CODEC_ID_WAVPACK ||
        QString::fromLatin1(avcodec_get_name(c->codec_id)).startsWith("pcm_");
    if(cueStart<0 && !newExactCodec && seekMs>=2000 && c->sample_rate>=8000 && c->sample_rate<=384000){
        const auto *st=in->fmt->streams[index];
        if(st->time_base.num>0 && st->time_base.den>0){
            const auto origin=st->start_time==AV_NOPTS_VALUE?int64_t(0):st->start_time;
            const auto delta=av_rescale_q(seekMs-2000,AVRational{1,1000},st->time_base);
            if(delta>=0 && origin<=INT64_MAX-delta){
                const auto ts=origin+delta;
                if(avformat_seek_file(in->fmt,index,INT64_MIN,ts,ts,0)>=0){avcodec_flush_buffers(c);timestampSeek=true;}
                else {in=std::make_unique<Input>(path);index=in->open();c=in->codec;}
            }
        }
    }
    const int rate=c->sample_rate,ch=c->ch_layout.nb_channels;
    if(rate<8000||rate>384000||ch<1||ch>8)fail("Unsupported PCM rate or channels");
    const auto sampleType=av_get_packed_sample_fmt(c->sample_fmt);
    const bool integerType=sampleType==AV_SAMPLE_FMT_U8 || sampleType==AV_SAMPLE_FMT_S16 || sampleType==AV_SAMPLE_FMT_S32;
    const bool pcmCodec=av_get_exact_bits_per_sample(c->codec_id)>0 &&
        QString::fromLatin1(avcodec_get_name(c->codec_id)).startsWith("pcm_");
    const bool integerCodec=music && (c->codec_id==AV_CODEC_ID_FLAC || c->codec_id==AV_CODEC_ID_APE || c->codec_id==AV_CODEC_ID_ALAC ||
        (c->codec_id==AV_CODEC_ID_WAVPACK && integerType) || (pcmCodec && integerType));
    const bool floatingLossless=music && (c->codec_id==AV_CODEC_ID_WAVPACK || pcmCodec) && sampleType==AV_SAMPLE_FMT_FLT;
    if(music && (pcmCodec || c->codec_id==AV_CODEC_ID_WAVPACK) && !integerType && !floatingLossless)
        fail("Unsupported exact PCM representation (including Float64)");
    int bits=c->bits_per_raw_sample;
    if(!bits)bits=in->fmt->streams[index]->codecpar->bits_per_raw_sample;
    if(!bits && pcmCodec)bits=av_get_exact_bits_per_sample(c->codec_id);
    if(integerCodec && (bits<0||bits>32))fail("Invalid integer source precision");
    QList<PaSampleFormat> formats;
    if(!music) formats={paInt16,paInt24,paInt32};
    else if(integerCodec) formats=bits==0?QList<PaSampleFormat>{paInt32}:bits<=16?QList<PaSampleFormat>{paInt16,paInt24,paInt32}:bits<=24?QList<PaSampleFormat>{paInt24,paInt32}:QList<PaSampleFormat>{paInt32};
    else if(floatingLossless) formats={paFloat32};
    else formats={paFloat32,paInt32};
    if(music && integerCodec && dev.host==paWASAPI && bits>0 && bits<=24)formats.append(paCustomFormat);
    if(music && dev.host==paWASAPI && options.pcm){
        if(integerCodec && !options.acceptsFlac(bits))fail("Selected PCM format cannot preserve source integer precision");
        if(floatingLossless)fail("Float32 source requires Auto PCM mode");
        if(integerCodec) formats={options.pcm==16?paInt16:options.pcm==24?paInt24:options.pcm==2432?paCustomFormat:paInt32};
    }
    const auto range=NativeAudio::localRange(rate,seekMs,cueStart,cueEnd);
    if(!range)fail("Invalid local sample range");
    Output out;out.music=music;out.startMs=seekMs;out.meterEvents=meterEvents;
    // Not all PCM-named codecs are lossless (e.g. mu-law, A-law); WavPack may be hybrid.
    const bool linearPcm = c->codec_id==AV_CODEC_ID_PCM_U8 || c->codec_id==AV_CODEC_ID_PCM_S16LE ||
        c->codec_id==AV_CODEC_ID_PCM_S16BE || c->codec_id==AV_CODEC_ID_PCM_S24LE ||
        c->codec_id==AV_CODEC_ID_PCM_S24BE || c->codec_id==AV_CODEC_ID_PCM_S32LE || c->codec_id==AV_CODEC_ID_PCM_S32BE;
    out.exactLosslessInteger=integerCodec && integerType && (c->codec_id==AV_CODEC_ID_FLAC ||
        c->codec_id==AV_CODEC_ID_APE || c->codec_id==AV_CODEC_ID_ALAC || linearPcm);
    const auto *durationStream=in->fmt->streams[index];
    const auto durationMs=durationStream->duration>0 ? av_rescale_q(durationStream->duration,durationStream->time_base,AVRational{1,1000}) :
      (in->fmt->duration>0 ? av_rescale_q(in->fmt->duration,AVRational{1,AV_TIME_BASE},AVRational{1,1000}) : 0);
    if(cueEnd>=0)out.sourceDurationMs=(cueEnd-cueStart)*1000/75;
    else if(durationMs>0 && durationMs<=86400000)out.sourceDurationMs=std::max<qint64>(0,durationMs-(cueStart<0?0:cueStart*1000/75));
    if(dev.host==paWASAPI)out.options=options;
    bool floatOut=false;
    if(checkWidth){if(!integerCodec||checkWidth<2||checkWidth>4)fail("Offline test requires integer PCM source and 16/24/32 bit output");out.testOnly=true;out.rate=rate;out.channels=ch;out.bytes=checkWidth;out.validBits=checkWidth*8;}
    else floatOut=out.open(dev,rate,ch,formats);
    const auto dst=floatOut?AV_SAMPLE_FMT_FLT:out.bytes==2?AV_SAMPLE_FMT_S16:AV_SAMPLE_FMT_S32;
    Swr convert;Frame f;Packet packet;if(!f.p||!packet.p)fail("Decoder allocation failed");
    AVSampleFormat src=AV_SAMPLE_FMT_NONE; qint64 skip=range->first;
    qint64 remaining=range->count;
    auto take=[&](int n){if(remaining<0)return n; const int used=int(std::min<qint64>(remaining,n));remaining-=used;return used;};
    const auto targetSample=skip;
    bool reached=false;
    auto dropSamples=[&](int samples){
        if(reached || samples==0)return 0;
        int drop=0;
        if(timestampSeek){
            const auto *st=in->fmt->streams[index];
            const auto pts=f.p->best_effort_timestamp;
            const auto origin=st->start_time==AV_NOPTS_VALUE?int64_t(0):st->start_time;
            if(pts==AV_NOPTS_VALUE || (origin>0 && pts<INT64_MIN+origin) || (origin<0 && pts>INT64_MAX+origin))fail("Seek: missing or invalid timestamps");
            const auto first=av_rescale_q(pts-origin,st->time_base,AVRational{1,rate});
            const auto checked=NativeAudio::samplesToDrop(targetSample,first,samples);
            if(!checked)fail("Seek: decoder landed after target");
            drop=*checked;
        }else {drop=int(std::min<qint64>(skip,samples));skip-=drop;}
        if(drop<samples){reached=true;skip=0;}
        return drop;
    };
    auto frame=[&]{
        if(f.p->sample_rate!=rate||av_channel_layout_compare(&f.p->ch_layout,&c->ch_layout)!=0)fail("PCM format changed inside track");
        auto fmt=static_cast<AVSampleFormat>(f.p->format);
        if(integerCodec){
            // Preserve integer PCM for both packed and planar FFmpeg decoders.
            const auto packedType=av_get_packed_sample_fmt(fmt);
            const int srcWidth=packedType==AV_SAMPLE_FMT_U8?1:packedType==AV_SAMPLE_FMT_S16?2:packedType==AV_SAMPLE_FMT_S32?4:0;
            const bool planar=av_sample_fmt_is_planar(fmt);
            const int samples=f.p->nb_samples;
            if(!srcWidth||samples<0||samples>1048576||!f.p->extended_data)fail("Invalid integer PCM frame");
            if(!samples)return;
            if(f.p->linesize[0]<0 || size_t(f.p->linesize[0])<size_t(samples)*(planar?1:ch)*srcWidth)fail("Short decoded PCM buffer");
            for(int plane=0;plane<(planar?ch:1);++plane)if(!f.p->extended_data[plane])fail("Missing decoded PCM plane");
            const int drop=dropSamples(samples);
            const int n=take(samples-drop);if(!n)return;
            std::vector<unsigned char> packed(size_t(n)*ch*out.bytes);
            for(int i=0;i<n;++i)for(int channel=0;channel<ch;++channel){
                const auto *p=f.p->extended_data[planar?channel:0]+size_t(planar?drop+i:(drop+i)*ch+channel)*srcWidth;
                const int32_t v=NativeAudio::widenInteger(p,srcWidth);
                const auto pos=size_t(i*ch+channel)*out.bytes;
                if(!NativeAudio::packExactValid(v,unsigned(out.bytes),unsigned(out.validBits),std::span(packed).subspan(pos,size_t(out.bytes))))fail("Driver PCM format would truncate integer samples");
            }
            out.push(packed,n);return;
        }
        if(floatingLossless){
            // Interleave Float32 without numeric conversion; hardware may still alter it.
            if(!floatOut || av_get_packed_sample_fmt(fmt)!=AV_SAMPLE_FMT_FLT)fail("Float PCM precision changed");
            const bool planar=av_sample_fmt_is_planar(fmt);
            const int samples=f.p->nb_samples;
            if(samples<0||samples>1048576||!f.p->extended_data)fail("Invalid Float32 PCM frame");
            if(!samples)return;
            if(f.p->linesize[0]<0 || size_t(f.p->linesize[0])<size_t(samples)*(planar?1:ch)*4)fail("Short decoded Float32 buffer");
            for(int plane=0;plane<(planar?ch:1);++plane)if(!f.p->extended_data[plane])fail("Missing decoded Float32 plane");
            const int drop=dropSamples(samples);const int n=take(samples-drop);if(!n)return;
            if(!planar){out.push(std::span<const unsigned char>(f.p->extended_data[0]+size_t(drop)*ch*4,size_t(n)*ch*4),n);return;}
            std::vector<unsigned char> packed(size_t(n)*ch*4);
            for(int i=0;i<n;++i)for(int channel=0;channel<ch;++channel)
                std::memcpy(packed.data()+size_t(i*ch+channel)*4,f.p->extended_data[channel]+size_t(drop+i)*4,4);
            out.push(packed,n);return;
        }
        if(!convert.p){src=fmt;avCheck(swr_alloc_set_opts2(&convert.p,&c->ch_layout,dst,rate,&c->ch_layout,src,rate,0,nullptr),"PCM layout");avCheck(swr_init(convert.p),"PCM conversion");}
        if(fmt!=src||f.p->nb_samples<0||f.p->nb_samples>1048576)fail("Unsupported frame");
        const int samples=f.p->nb_samples;
        if(!samples)return;
        if(!f.p->extended_data)fail("Missing decoded PCM");
        const int width=av_get_bytes_per_sample(dst);std::vector<unsigned char> pcm(size_t(samples)*ch*width);
        uint8_t *dstData[]={pcm.data()}; const uint8_t *srcData[8]{};
        const int planes=av_sample_fmt_is_planar(src)?ch:1; for(int i=0;i<planes;++i){srcData[i]=f.p->extended_data[i]; if(!srcData[i])fail("Missing decoded PCM plane");}
        const int srcWidth=av_get_bytes_per_sample(src);
        if(srcWidth<=0 || f.p->linesize[0]<0 || size_t(f.p->linesize[0])<size_t(samples)*srcWidth*(planes==1?ch:1))fail("Short decoded PCM plane");
        int n=swr_convert(convert.p,dstData,samples,srcData,samples);avCheck(n,"Convert PCM");if(n!=samples)fail("Unexpected PCM resampling delay");
        const int drop=dropSamples(n);n=take(n-drop);if(!n)return;
        const unsigned char *data=pcm.data()+size_t(drop)*ch*width;
        if(!music){ // only the warning, never the source track
            for(int i=0;i<n*ch;++i){auto *p=pcm.data()+size_t(drop*ch+i)*width;if(width==2){int16_t v;std::memcpy(&v,p,2);v=int16_t(v*0.55);std::memcpy(p,&v,2);}else{int32_t v;std::memcpy(&v,p,4);v=int32_t(v*0.55);std::memcpy(p,&v,4);}}
        }
        if(out.bytes==3){std::vector<unsigned char> packed(size_t(n)*ch*3);for(int i=0;i<n*ch;++i){int32_t v;std::memcpy(&v,data+size_t(i)*4,4);if(!NativeAudio::pack24(v,std::span(packed).subspan(size_t(i)*3,3)))fail("Invalid PCM24 destination");}out.push(packed,n);}
        else out.push(std::span<const unsigned char>(pcm).subspan(size_t(drop)*ch*width),n);
    };
    auto drain=[&]{for(;remaining!=0;){int e=avcodec_receive_frame(c,f.p);if(e==AVERROR(EAGAIN)||e==AVERROR_EOF)return;avCheck(e,"Decode frame");frame();av_frame_unref(f.p);}};
    int e=AVERROR_EOF;while(remaining!=0 && (e=av_read_frame(in->fmt,packet.p))>=0){if(packet.p->stream_index==index){avCheck(avcodec_send_packet(c,packet.p),"Decode packet");drain();}av_packet_unref(packet.p);}
    if(remaining!=0){if(e!=AVERROR_EOF)avCheck(e,"Read audio packet");avCheck(avcodec_send_packet(c,nullptr),"Flush decoder");drain();}
    if(remaining>0)fail("CUE endpoint exceeds decoded audio");
    if(!reached)fail("Seek beyond decoded audio");out.finish();
}
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv); av_log_set_level(AV_LOG_QUIET);
    try{
        auto args=app.arguments();
        if(args.size()==2 && args[1]=="--selftest") {report({{"event","selftest"},{"portaudio",QString::fromUtf8(Pa_GetVersionText())},{"ffmpeg",QString::fromUtf8(av_version_info())}});return 0;}
        if((args.size()==4 || args.size()==5 || args.size()==7) && args[1]=="--decode-check"){
            bool ok=false;const int width=args[3].toInt(&ok);if(!ok||width<2||width>4||!QFileInfo(args[2]).isFile())fail("Invalid offline decode arguments");
            qint64 ms=0;if(args.size()>=5){ms=args[4].toLongLong(&ok);if(!ok||ms<0||ms>86400000)fail("Invalid seek position");}
            qint64 start=-1,end=-1;if(args.size()==7){bool a=false,b=false;start=args[5].toLongLong(&a);end=args[6].toLongLong(&b);if(!a||!b||start<0)fail("Invalid CUE range");}
            playFile(Device{},args[2],ms,true,width,{},start,end);return 0;
        }
        // A persistent, independent COM process: no PortAudio stream or Qt GUI
        // is created. The parent owns a watchdog and can terminate a stuck driver.
        if((args.size()==3 || args.size()==4) && args[1]=="--endpoint-volume"){
            std::optional<float> restore;
            if(args.size()==4){bool ok=false;const auto v=args[3].toFloat(&ok);if(!ok||!EndpointVolume::valid(v))fail("Invalid endpoint volume");restore=v;}
            EndpointVolume::Session session;
            auto send=[&](const std::optional<EndpointVolume::Snapshot> &snap){
                if(!snap){report({{"event","endpoint-volume"},{"supported",false}});return false;}
                QJsonObject msg{{"event","endpoint-volume"},{"supported",true},{"volume",double(snap->level)}};
                if(snap->hardwareMute)msg.insert("muted",*snap->hardwareMute);
                report(msg);return true;
            };
            if(!session.open(args[2])){send({});return 0;}
            if(!send(session.access(restore,true)))return 0;
            char input[128];
            while(std::fgets(input,sizeof input,stdin)){
                if(!std::strchr(input,'\n'))fail("Invalid endpoint command length");
                const QString cmd=QString::fromLatin1(input).trimmed();
                if(cmd=="read"){if(!send(session.access()))return 0;continue;}
                if(cmd.startsWith("set ")){bool ok=false;const auto v=cmd.mid(4).toFloat(&ok);if(!ok||!EndpointVolume::valid(v))fail("Invalid endpoint volume command");if(!send(session.access(v)))return 0;continue;}
                fail("Unknown endpoint command");
            }
            return 0;
        }
        PortAudio pa;
        if(args.size()==2 && args[1]=="--list") {QJsonArray rows;QStringList ambiguous;for(const auto &d:devices(&ambiguous))rows.append(QJsonObject{{"id",d.id},{"title",d.title},{"endpointId",endpointId(d)}});report({{"event","devices"},{"items",rows},{"ambiguous",QJsonArray::fromStringList(ambiguous)}});return 0;}
        // Optional endpoint guard for playback selected through discovery, never resolve by name alone when controlling volume.
        struct MeterEvents { std::array<HANDLE,3> handles{}; ~MeterEvents(){for(auto handle:handles)if(handle)CloseHandle(handle);} } meterEvents;
        if(args.size()>=2 && args[args.size()-2]=="--meter-events") {
            const auto name=args.last();args.removeLast();args.removeLast();
            if(args.size()<2 || args[1]!="--play" || !name.startsWith("Local\\YaMusic-meter-") || name.size()>100)fail("Invalid meter event");
            // Fail closed: playback remains available with no metering if the event is unavailable.
            bool complete=true;
            for(int i=0;i<3;++i){
                const QString eventName=name+QStringLiteral("-")+QString::number(i);
                meterEvents.handles[i]=OpenEventW(SYNCHRONIZE,FALSE,reinterpret_cast<LPCWSTR>(eventName.utf16()));
                if(!meterEvents.handles[i]){complete=false;break;}
            }
            if(!complete)for(auto &handle:meterEvents.handles){if(handle)CloseHandle(handle);handle=nullptr;}
        }
        QString expectedEndpoint;
        if(args.size()>=2 && args[args.size()-2]=="--endpoint") {
            expectedEndpoint=args.last();args.removeLast();args.removeLast();
            if(expectedEndpoint.isEmpty() || args.size()<2 || (args[1]!="--play" && args[1]!="--tone"))fail("Invalid endpoint guard");
        }
        NativeAudio::ExclusiveOptions options;
        auto parseOptions=[&](int i){
            bool a=false,b=false;
            if(args[i]!="event"&&args[i]!="polling")fail("Invalid timing mode");
            options={args[i]=="polling",args[i+1].toInt(&a),args[i+2].toInt(&b)};
            if(!a||!b||!options.valid())fail("Invalid exclusive options");
        };
        if(args.size()==7 && args[1]=="--tone"){
            parseOptions(4);bool ok=false;const int rate=args[3].toInt(&ok);
            if(!ok||!(rate==44100||rate==48000||rate==88200||rate==96000||rate==192000))fail("Invalid tone rate");
            for(const auto &d:devices())if(d.id==args[2]&&d.host==paWASAPI){
                if(expectedEndpoint.isEmpty() || endpointId(d)!=expectedEndpoint)fail("Selected WASAPI tone endpoint changed; refresh devices");
                Output out;out.options=options;
                QList<PaSampleFormat> formats={paInt16,paInt24,paInt32,paCustomFormat};
                if(options.pcm)formats={options.pcm==16?paInt16:options.pcm==24?paInt24:options.pcm==2432?paCustomFormat:paInt32};
                out.open(d,rate,2,formats);
                std::vector<unsigned char> chunk(size_t(1024)*2*out.bytes);
                for(int offset=0;offset<rate*5;){const int n=std::min(1024,rate*5-offset);
                    for(int i=0;i<n;++i){const auto t=offset+i;const double envelope=std::min(1.0,double(std::min(t,rate*5-1-t))/(rate*0.02));
                        const int16_t v=int16_t(std::lround(1036.0*envelope*std::sin(2*std::numbers::pi*1000*t/rate)));
                        for(int ch=0;ch<2;++ch)if(!NativeAudio::packExactValid(NativeAudio::widen16(v),out.bytes,out.validBits,std::span(chunk).subspan(size_t(i*2+ch)*out.bytes,out.bytes)))fail("Tone packing failed");}
                    out.push(chunk,n);offset+=n;
                }
                out.finish();report({{"event","done"}});return 0;
            }fail("Exclusive device not found");
        }
        if((args.size()!=6&&args.size()!=9&&args.size()!=11)||args[1]!="--play")fail("Invalid native playback arguments");
        if(args.size()>=9)parseOptions(6);
        qint64 cueStart=-1,cueEnd=-1;if(args.size()==11){bool a=false,b=false;cueStart=args[9].toLongLong(&a);cueEnd=args[10].toLongLong(&b);if(!a||!b||cueStart<0)fail("Invalid CUE range");}
        bool ok=false;auto ms=args[4].toLongLong(&ok);if(!ok||ms<0||ms>86400000||!QFileInfo(args[3]).isFile())fail("Invalid local source or position");
        for(const auto &d:devices())if(d.id==args[2]){
            if(!expectedEndpoint.isEmpty() && endpointId(d)!=expectedEndpoint)fail("Selected WASAPI endpoint changed; refresh devices");
            if(args[5]=="warning"&&ms==0){try{playFile(d,":/native/mp3-warning.wav",0,false,0,options);report({{"event","warning_finished"}});}catch(...){report({{"event","warning_failed"}});}}
            playFile(d,args[3],ms,true,0,options,cueStart,cueEnd,meterEvents.handles);report({{"event","done"}});return 0;
        }
        fail("Selected native device is unavailable");
    }catch(const std::exception &e){report({{"event","error"},{"message",QString::fromUtf8(e.what())}});return 1;}
}
