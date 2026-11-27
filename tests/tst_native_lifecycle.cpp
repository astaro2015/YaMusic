#include "../src/NativeAudio/NativeLifecycle.h"
#include "../src/NativeAudio/NativeProtocol.h"
#include "../src/Player/DecodeValidation.h"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <iterator>
#include <string>
#include <type_traits>
using namespace NativeAudio;
struct Owner : NonCopyable { int* p=nullptr; };
static_assert(!std::is_copy_constructible_v<Owner>);
static_assert(!std::is_copy_assignable_v<Owner>);
static_assert(!std::is_move_constructible_v<Owner>);
static_assert(!std::is_move_assignable_v<Owner>);
int main(int argc,char **argv){
    // Real FFmpeg reports can be piped into the production parser by the
    // integration fixture. Exit 1 means the report is rejected.
    if(argc==3 && std::string_view(argv[1])=="--validate-report") {
        std::int64_t ms=0; const std::string_view number(argv[2]);
        const auto result=std::from_chars(number.data(),number.data()+number.size(),ms);
        if(result.ec!=std::errc{} || result.ptr!=number.data()+number.size())return 2;
        const std::string report((std::istreambuf_iterator<char>(std::cin)),{});
        return DecodeValidation::complete(report,ms)?0:1;
    }
    assert(Protocol::started(44100,2,24,"integer","ASIO"));
    assert(Protocol::started(96000,8,32,"float","WASAPI Exclusive"));
    assert(!Protocol::started(44100,2,24,"float","ASIO"));
    assert(!Protocol::started(0,2,16,"integer","ASIO"));
    assert(!Protocol::started(44100,0,16,"integer","ASIO"));
    assert(!Protocol::started(44100,1.5,16,"integer","ASIO"));
    assert(!Protocol::started(44100,2,16,"integer","bad"));
    assert(!Protocol::started(44100,2,16,"bad","ASIO"));
    assert(!Protocol::started(NAN,2,16,"integer","ASIO"));
    assert(Protocol::requestedPrecision(32,24,"integer","WASAPI Exclusive"));
    assert(!Protocol::requestedPrecision(32,24,"integer","ASIO"));
    assert(!Protocol::requestedPrecision(32,24,"float","WASAPI Exclusive"));
    assert(!Protocol::requestedPrecision(24,32,"integer","WASAPI Exclusive"));
    assert(!Protocol::requestedPrecision(32,NAN,"integer","WASAPI Exclusive"));
    assert(Protocol::requestedPrecision(16,16,"integer","ASIO"));
    assert(Protocol::requestedPrecision(32,32,"float","ASIO"));
    assert(Protocol::buffering(100.5,88200,44100));
    assert(Protocol::buffering(-1,88200,1)); // unknown latency; short file
    assert(!Protocol::buffering(-2,88200,44100));
    assert(!Protocol::buffering(NAN,88200,44100));
    assert(!Protocol::buffering(0,88200,88201));
    assert(!Protocol::buffering(0,1048577,1));
    assert(!Protocol::buffering(0,88200,0));
    assert(Protocol::position(86400000,0,0));
    assert(!Protocol::position(86400001,0,0));
    assert(!Protocol::position(1,-1,0));
    assert(!Protocol::position(1,0,INFINITY));
    assert(!Protocol::position(0.5,0,0));
    assert(!Protocol::counter(9007199254740992.0));
    assert(!DecodeValidation::nonEmptyPcmHash("SHA256=e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    assert(DecodeValidation::nonEmptyPcmHash("SHA256=ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb"));
    assert(!DecodeValidation::nonEmptyPcmHash("SHA256=garbage"));
    assert(!DecodeValidation::nonEmptyPcmHash(""));
    assert(!DecodeValidation::nonEmptyPcmHash("SHA256=za978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb"));
    const auto goodProgress="SHA256=ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb\nout_time_us=60000000\nprogress=end";
    assert(DecodeValidation::complete(goodProgress,60000));
    assert(DecodeValidation::complete(goodProgress,0));
    assert(!DecodeValidation::complete(goodProgress,180000));
    assert(!DecodeValidation::complete("SHA256=ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb\nout_time_us=0\nprogress=end",0));
    assert(!DecodeValidation::complete("SHA256=ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb\nout_time_us=1000\nprogress=continue",0));
    assert(pausePhase(Phase::Staging)==Phase::PausedStaging);
    assert(pausePhase(Phase::PausedStaging)==Phase::PausedStaging);
    assert(stagingFinished(Phase::PausedStaging)==Phase::Paused);
    assert(stagingFinished(resumeStaging(Phase::PausedStaging))==Phase::LaunchPending);
    assert(stagingFinished(Phase::Idle)==Phase::Idle);
    assert(stagingFinished(Phase::Error)==Phase::Error);
    assert(pausePhase(Phase::Running)==Phase::Paused);
    for(auto p:{Phase::Idle,Phase::Staging,Phase::PausedStaging,Phase::Paused,Phase::LaunchPending,Phase::Error})assert(!acceptsEvents(p));
    for(auto p:{Phase::Starting,Phase::Running,Phase::Draining})assert(acceptsEvents(p));
    assert(preparing(Phase::Staging)&&preparing(Phase::LaunchPending)&&preparing(Phase::Starting));
    assert(!preparing(Phase::PausedStaging)&&!preparing(Phase::Paused));
    assert(samplesToDrop(100,0,50)==50);
    assert(samplesToDrop(100,90,50)==10);
    assert(samplesToDrop(100,100,50)==0);
    assert(!samplesToDrop(100,101,50));
    assert(samplesToDrop(0,-10,50)==10);
    assert(samplesToDrop(INT64_MAX,INT64_MIN,50)==50);
    assert(samplesToDrop(INT64_MAX,0,50)==50);
    assert(!samplesToDrop(-1,0,50));
    assert(!samplesToDrop(0,0,-1));
    for(int target=0;target<512;++target)
        for(int first=-64;first<=target;++first)
            assert(samplesToDrop(target,first,64)==std::min(64,target-first));
    std::cout<<"PASS noncopyable owners, native phase policy, timestamp trimming, IPC scalar schema and nonempty PCM hash\n";
}
