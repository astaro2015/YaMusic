#pragma once
#include <atomic>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
#include <stdexcept>
#include <span>
#include <optional>

namespace NativeAudio {
// A music player can trade startup latency for a larger supply of exact PCM.
// Keep ASIO and the short MP3 warning on the previous buffering policy.
struct BufferPlan { size_t capacityFrames, prefillFrames; };
[[nodiscard]] inline BufferPlan bufferPlan(int rate, bool exclusiveMusic) {
    if(rate<8000 || rate>384000) throw std::invalid_argument("PCM sample rate");
    const auto r=static_cast<size_t>(rate);
    return exclusiveMusic ? BufferPlan{2*r,r} : BufferPlan{std::max(size_t(1024),r),r/4};
}
// Classify a pull using EOF acquired AFTER the pull, then ring availability.
// Once EOF is observed, all producer writes precede that acquire and no more
// frames may be published. A partial pull followed by pending audio is a gap,
// even if EOF became true while the callback was running.
struct PullStatus { size_t missingFrames; bool complete; };
[[nodiscard]] inline PullStatus classifyPull(size_t requested, size_t delivered,
                                              bool eofAfter, size_t pendingAfterEof) noexcept {
    const bool complete = eofAfter && pendingAfterEof == 0;
    return {complete || delivered >= requested ? 0 : requested - delivered, complete};
}
// Single producer and single real-time consumer. No allocation, locks or I/O in callback.
class PcmRing {
    const size_t frameBytes_, capacity_;
    std::vector<unsigned char> data_;
    alignas(64) std::atomic<uint64_t> written_{0};
    alignas(64) std::atomic<uint64_t> read_{0};
public:
    PcmRing(size_t frames, size_t frameBytes): frameBytes_(frameBytes), capacity_(frames),
        data_(frames && frames<=1048576 && frameBytes && frameBytes<=64 ? frames*frameBytes : throw std::invalid_argument("PCM ring size")) {}
    size_t available() const { const auto r=read_.load(std::memory_order_acquire); return size_t(written_.load(std::memory_order_acquire)-r); }
    uint64_t consumed() const { return read_.load(std::memory_order_acquire); }
    [[nodiscard]] std::optional<size_t> push(std::span<const unsigned char> buffer, size_t frames) {
        if (frames > buffer.size()/frameBytes_) return std::nullopt;
        const auto *p = buffer.data();
        auto w=written_.load(std::memory_order_relaxed), r=read_.load(std::memory_order_acquire);
        size_t n=std::min(frames, capacity_-size_t(w-r)), offset=size_t(w%capacity_);
        size_t a=std::min(n,capacity_-offset);
        if(a) std::memcpy(data_.data()+offset*frameBytes_,p,a*frameBytes_);
        if(n>a) std::memcpy(data_.data(),p+a*frameBytes_,(n-a)*frameBytes_);
        written_.store(w+n,std::memory_order_release); return n;
    }
    [[nodiscard]] std::optional<size_t> pull(std::span<unsigned char> buffer, size_t frames) {
        if (frames > buffer.size()/frameBytes_) return std::nullopt;
        auto *p = buffer.data();
        auto r=read_.load(std::memory_order_relaxed), w=written_.load(std::memory_order_acquire);
        size_t n=std::min(frames,size_t(w-r)), offset=size_t(r%capacity_);
        size_t a=std::min(n,capacity_-offset);
        if(a) std::memcpy(p,data_.data()+offset*frameBytes_,a*frameBytes_);
        if(n>a) std::memcpy(p+a*frameBytes_,data_.data(),(n-a)*frameBytes_);
        if(frames>n) std::memset(p+n*frameBytes_,0,(frames-n)*frameBytes_);
        read_.store(r+n,std::memory_order_release); return n;
    }
};
// FFmpeg integer PCM is left aligned. 24-bit packing discards only padding.
[[nodiscard]] inline bool pack24(int32_t sample, std::span<unsigned char> dst) {
    if (dst.size()<3) return false;
    auto u=static_cast<uint32_t>(sample);
    dst[0]=static_cast<unsigned char>(u>>8); dst[1]=static_cast<unsigned char>(u>>16); dst[2]=static_cast<unsigned char>(u>>24);
    return true;
}
// Signed integer PCM is left-aligned to 32 bits. Narrowing is allowed only
// if the removed padding is zero; never silently truncate a real sample.
[[nodiscard]] inline bool packExact(int32_t sample, unsigned width, std::span<unsigned char> dst) {
    if(width<2||width>4||dst.size()<width)return false;
    const uint32_t u=static_cast<uint32_t>(sample);
    const unsigned shift=32-width*8;
    if(shift && (u & ((uint32_t(1)<<shift)-1)))return false;
    if(width==3)return pack24(sample,dst);
    for(unsigned i=0;i<width;++i)dst[i]=static_cast<unsigned char>(u>>(shift+8*i));
    return true;
}
// A wider container may carry fewer valid bits (WASAPI 24-in-32).
[[nodiscard]] inline bool packExactValid(int32_t sample, unsigned width, unsigned validBits,
                                         std::span<unsigned char> dst) {
    if(width<2||width>4||validBits==0||validBits>width*8)return false;
    const unsigned shift=32-validBits;
    if(shift && (static_cast<uint32_t>(sample) & ((uint32_t(1)<<shift)-1)))return false;
    return packExact(sample,width,dst);
}
inline int32_t widen16(int16_t sample){ return int32_t(sample)*65536; }
}
