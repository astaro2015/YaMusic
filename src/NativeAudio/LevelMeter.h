#pragma once
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace AudioMeter {
enum class Format { U8, S16, S24, S32, F32 };
// Stable IDs shared with settings and native IPC. -1 denotes disabled.
enum class Mode : int { Rms=0, Peak=1, Vu=2 };
inline constexpr bool validMode(int mode) noexcept { return mode>=0 && mode<=2; }
struct Peaks { float left=0, right=0; };
inline unsigned bytes(Format f) noexcept {
    switch(f){case Format::U8:return 1;case Format::S16:return 2;case Format::S24:return 3;default:return 4;}
}
// PCM is little-endian on the supported Windows x64 target. Unaligned loads
// are assembled explicitly; no aliasing, writes, allocation or DSP.
inline float magnitude(const unsigned char* p, Format f) noexcept {
    if(f==Format::U8)return std::abs(int(p[0])-128)/128.f;
    const unsigned n=bytes(f);std::uint32_t x=0;
    for(unsigned i=0;i<n;++i)x|=std::uint32_t(p[i])<<(8*i);
    if(f==Format::F32){const float v=std::bit_cast<float>(x);return std::isfinite(v)?std::min(1.f,std::abs(v)):0.f;}
    const auto sign=std::uint32_t(1)<<(n*8-1);
    const auto mag=(x&sign)?(std::uint64_t(1)<<(n*8))-x:x;
    return float(double(mag)/double(sign));
}
inline Peaks measure(std::span<const unsigned char> pcm, unsigned channels, Format f) noexcept {
    Peaks peak;const auto n=bytes(f);
    if(channels==0||channels>64)return peak;
    const auto stride=std::size_t(channels)*n;
    for(std::size_t i=0;i+stride<=pcm.size();i+=stride){
        peak.left=std::max(peak.left,magnitude(pcm.data()+i,f));
        peak.right=std::max(peak.right,magnitude(pcm.data()+i+(channels==1?0:n),f));
    }
    return peak;
}
// RMS of actual PCM samples, smoothed in the power domain. The block
// mean is weighted by its audio duration, not by callback frequency.
// This is an RMS envelope, not a standardized analog VU measurement.
class RmsEnvelope {
    double leftPower=0, rightPower=0;
public:
    void reset() noexcept { leftPower=rightPower=0; }
    Peaks update(std::span<const unsigned char> pcm, unsigned channels,
                 Format f, unsigned sampleRate, double tau=0.080) noexcept {
        if(!channels || channels>64 || !sampleRate)return {};
        const auto n=bytes(f);const auto stride=std::size_t(channels)*n;
        const auto frames=pcm.size()/stride;
        if(!frames)return {};
        double l=0,r=0;
        for(std::size_t i=0;i<frames;++i){
            const auto* p=pcm.data()+i*stride;
            const double a=magnitude(p,f), b=magnitude(p+(channels==1?0:n),f);
            l+=a*a;r+=b*b;
        }
        // Exact exponential weighting for block mean.
        const double alpha=-std::expm1(-double(frames)/(double(sampleRate)*tau));
        leftPower+=alpha*(l/double(frames)-leftPower);
        rightPower+=alpha*(r/double(frames)-rightPower);
        return {float(std::sqrt(std::max(0.,leftPower))),float(std::sqrt(std::max(0.,rightPower)))};
    }
};
// One selected algorithm per block; no extra scan for inactive modes.
// Peak uses instantaneous block maximum and a 150 ms amplitude release;
// VU is an explicitly uncalibrated slow RMS envelope, still in dBFS.
class Envelope {
    RmsEnvelope rms;
    Peaks peak;
    int lastMode=-1;
public:
    void reset() noexcept { rms.reset(); peak={}; lastMode=-1; }
    Peaks update(std::span<const unsigned char> pcm, unsigned channels,
                 Format f, unsigned sampleRate, Mode mode) noexcept {
        const int id=static_cast<int>(mode);
        if(!validMode(id) || !channels || channels>64 || !sampleRate)return {};
        const auto frames=pcm.size()/(std::size_t(channels)*bytes(f));
        if(!frames)return {};
        if(lastMode!=id){reset();lastMode=id;}
        if(mode!=Mode::Peak)return rms.update(pcm,channels,f,sampleRate,mode==Mode::Vu?0.300:0.080);
        const auto p=measure(pcm,channels,f);
        const auto decay=float(std::exp(-double(frames)/(double(sampleRate)*0.150)));
        peak={std::max(p.left,peak.left*decay),std::max(p.right,peak.right*decay)};
        return peak;
    }
};
// Shared uses two independent Qt renderers. No phase/time alignment is
// available, so RMS is an uncorrelated-power estimate and Peak is a
// conservative amplitude bound, not a sample-accurate mixed signal.
inline Peaks estimateOverlap(Peaks a, Peaks b, double gainA, double gainB, Mode mode) noexcept {
    const auto weight=[](double g){return std::isfinite(g)?std::clamp(g,0.,1.):0.;};
    const auto value=[](float v){return std::isfinite(v)?std::clamp(double(v),0.,1.):0.;};
    const auto combine=[&](float x,float y){
        const double l=value(x)*weight(gainA), r=value(y)*weight(gainB);
        return float(std::min(1., mode==Mode::Peak ? l+r : std::sqrt(l*l+r*r)));
    };
    return {combine(a.left,b.left),combine(a.right,b.right)};
}
// Single atomic word for coherent stereo peak snapshots. Top bit marks valid,
// including digital silence. Scale uses 24-bit precision, not audio processing.
constexpr std::uint64_t valid=std::uint64_t(1)<<63;
constexpr std::uint64_t mask=0xffffff;
inline std::uint64_t pack(Peaks p) noexcept {
    auto q=[](float x){return std::uint64_t(std::clamp(x,0.f,1.f)*float(mask));};
    return valid|q(p.left)|(q(p.right)<<24);
}
inline Peaks unpack(std::uint64_t x) noexcept {
    return {float(x&mask)/float(mask),float((x>>24)&mask)/float(mask)};
}
inline std::uint64_t merge(std::uint64_t a,std::uint64_t b) noexcept {
    return valid|std::max(a&mask,b&mask)|(std::max((a>>24)&mask,(b>>24)&mask)<<24);
}
// One lock-free word: generation and enable state travel with the peaks.
// A callback that began before a disable/re-enable cannot publish into the new epoch.
class Mailbox {
    static constexpr std::uint64_t modeMask=std::uint64_t(3)<<61;
    static constexpr std::uint64_t epochMask=std::uint64_t(0x1fff)<<48;
    static constexpr std::uint64_t controlMask=modeMask|epochMask;
    std::atomic<std::uint64_t> word{0};
public:
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    // Single control-thread writer; concurrent callback only changes peak bits.
    void select(int mode) noexcept {
        const auto old=word.load(std::memory_order_relaxed);
        const int selected=validMode(mode)?mode:-1;
        if(modeOf(old)==selected)return;
        const auto next=((old+(std::uint64_t(1)<<48))&epochMask)|(std::uint64_t(selected+1)<<61);
        word.store(next,std::memory_order_relaxed);
    }
    void enable(bool on) noexcept { select(on?0:-1); }
    std::uint64_t token() const noexcept {return word.load(std::memory_order_relaxed)&controlMask;}
    static int modeOf(std::uint64_t t) noexcept {return int((t&modeMask)>>61)-1;}
    static bool enabled(std::uint64_t t) noexcept {return modeOf(t)>=0;}
    void publish(std::uint64_t t, Peaks p) noexcept {
        if(!enabled(t))return;
        auto old=word.load(std::memory_order_relaxed);
        for(int attempt=0;attempt<3 && (old&controlMask)==t;++attempt){
            const auto next=t|merge(old,pack(p));
            if(word.compare_exchange_strong(old,next,std::memory_order_relaxed))return;
        }
    }
    // RMS is already an envelope. Do not retain the maximum between reports.
    void publishLatest(std::uint64_t t, Peaks p) noexcept {
        if(!enabled(t))return;
        auto old=word.load(std::memory_order_relaxed);
        for(int attempt=0;attempt<3 && (old&controlMask)==t;++attempt){
            if(word.compare_exchange_strong(old,t|pack(p),std::memory_order_relaxed))return;
        }
    }
    std::uint64_t take() noexcept {
        return word.fetch_and(controlMask,std::memory_order_relaxed)&~controlMask;
    }
};
}
