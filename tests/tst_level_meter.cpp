#include "../src/NativeAudio/LevelMeter.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <limits>
using namespace AudioMeter;
int main(){
    const auto near=[](float a,float b){return std::abs(a-b)<0.000001f;};
    std::array<unsigned char,8> stereo{0,0x80,0,0x40,0,0,0,0xc0};
    auto original=stereo;
    auto p=measure(stereo,2,Format::S16);assert(near(p.left,1)&&near(p.right,.5f));assert(stereo==original);
    p=measure(stereo,1,Format::S16);assert(p.left==p.right&&p.left==1);
    std::array<unsigned char,6> s24{0,0,0x80,0,0,0x20};p=measure(s24,2,Format::S24);assert(p.left==1&&p.right==.25f);
    std::array<unsigned char,8> s32{0,0,0,0x80,0,0,0,0xe0};p=measure(s32,2,Format::S32);assert(p.left==1&&p.right==.25f);
    std::array<unsigned char,2> u8{128,0};p=measure(u8,2,Format::U8);assert(p.left==0&&p.right==1);
    std::array<unsigned char,8> fp{0,0,0,0xbf,0,0,0x80,0x7f};p=measure(fp,2,Format::F32);assert(p.left==.5f&&p.right==0);
    p=measure(stereo,0,Format::S16);assert(p.left==0&&p.right==0);
    p=measure(std::span(stereo).first(3),2,Format::S16);assert(p.left==0&&p.right==0);
    assert(pack({0,0})==valid);
    p=unpack(merge(pack({.5f,.2f}),pack({.25f,.75f})));assert(near(p.left,.5f)&&near(p.right,.75f));
    assert((merge(0,pack({0,0}))&valid)!=0);
    Mailbox m;assert(!Mailbox::enabled(m.token()));m.publish(m.token(),{1,1});assert(!m.take());
    m.enable(true);const auto first=m.token();m.publish(first,{.5f,.2f});m.publish(first,{.25f,.75f});
    p=unpack(m.take());assert(near(p.left,.5f)&&near(p.right,.75f));assert(!m.take());
    m.publish(first,{1,1});m.enable(false);assert(!m.take());m.enable(true);const auto second=m.token();
    assert(first!=second);m.publish(first,{1,1});assert(!m.take());m.publish(second,{0,0});assert(m.take()==valid);
    m.enable(true);assert(m.token()==second);
    // Equal peaks, very different average energy: compressed/impulsive signal.
    std::array<unsigned char, 2000> dense{}, sparse{};
    for(std::size_t i=0;i<dense.size();i+=2)dense[i+1]=0x80;
    sparse[1]=0x80;
    RmsEnvelope a,b;
    auto d=a.update(dense,1,Format::S16,1000), q=b.update(sparse,1,Format::S16,1000);
    assert(d.left>.999f && q.left>.031f && q.left<.032f && d.left==d.right);
    assert(measure(dense,1,Format::S16).left==measure(sparse,1,Format::S16).left);
    // Same audio duration and constant power, independent of partitioning.
    RmsEnvelope whole,split;
    const auto once=whole.update(dense,1,Format::S16,10000);
    auto half=split.update(std::span(dense).first(1000),1,Format::S16,10000);
    half=split.update(std::span(dense).last(1000),1,Format::S16,10000);
    assert(near(once.left,half.left));
    const auto silence=split.update(std::array<unsigned char,2000>{},1,Format::S16,10000);
    assert(silence.left<half.left && silence.left>0);
    split.reset();assert(split.update(std::array<unsigned char,2000>{},1,Format::S16,10000).left==0);
    m.publishLatest(second,{.8f,.7f});m.publishLatest(second,{.2f,.3f});p=unpack(m.take());
    assert(near(p.left,.2f)&&near(p.right,.3f));m.enable(false);m.enable(true);m.publishLatest(second,{1,1});assert(!m.take());
    // Mode switching: clear the previous envelope, peak rise is immediate,
    // slow RMS has less rise for the same signal duration. No PCM writes.
    Envelope env; const auto inputCopy=dense;
    auto rms=env.update(dense,1,Format::S16,10000,Mode::Rms);
    auto vu=env.update(dense,1,Format::S16,10000,Mode::Vu);
    assert(near(rms.left,float(std::sqrt(-std::expm1(-0.1/0.080)))));
    assert(near(vu.left,float(std::sqrt(-std::expm1(-0.1/0.300)))));
    assert(vu.left<rms.left);
    auto pk=env.update(sparse,1,Format::S16,10000,Mode::Peak);
    assert(pk.left==1 && pk.right==1);
    pk=env.update(std::array<unsigned char,2000>{},1,Format::S16,10000,Mode::Peak);
    assert(near(pk.left,float(std::exp(-0.1/0.150))));
    assert(env.update(dense,1,Format::S16,10000,static_cast<Mode>(99)).left==0);
    assert(env.update(dense,0,Format::S16,10000,Mode::Peak).left==0);
    assert(env.update(dense,1,Format::S16,0,Mode::Peak).left==0);
    assert(dense==inputCopy);
    auto old=m.token();m.select(1);auto peakToken=m.token();
    assert(old!=peakToken && Mailbox::modeOf(peakToken)==1);
    m.publishLatest(old,{1,1});assert(!m.take());
    m.publishLatest(peakToken,{.25f,.75f});assert(m.take()&valid);
    m.select(2);auto vuToken=m.token();assert(Mailbox::modeOf(vuToken)==2);
    m.publishLatest(peakToken,{1,1});assert(!m.take());
    m.select(2);assert(m.token()==vuToken);
    m.select(-1);assert(!Mailbox::enabled(m.token()));
    m.publishLatest(vuToken,{1,1});assert(!m.take());
    m.select(99);assert(!Mailbox::enabled(m.token()));
    m.select(0);assert(Mailbox::modeOf(m.token())==0);
    // Separate voice estimates: never claim phase-aligned peak or RMS.
    p=estimateOverlap({1,.5f},{.5f,1},.5,.5,Mode::Rms);
    assert(near(p.left,std::sqrt(.3125f))&&near(p.right,p.left));
    p=estimateOverlap({1,.5f},{.5f,1},.5,.5,Mode::Peak);
    assert(near(p.left,.75f)&&near(p.right,.75f));
    p=estimateOverlap({.7f,.4f},{1,1},1,0,Mode::Vu);
    assert(near(p.left,.7f)&&near(p.right,.4f));
    p=estimateOverlap({1,1},{1,1},1,1,Mode::Peak);assert(p.left==1&&p.right==1);
    p=estimateOverlap({1,1},{1,1},std::numeric_limits<double>::quiet_NaN(),-1,Mode::Rms);assert(p.left==0&&p.right==0);
    std::puts("LevelMeter: stereo, mono, S16/S24/S32/U8/F32, silence, truncated data, coherent snapshots, Peak/RMS/VU envelope, mode transitions, read-only PCM PASS");
}
