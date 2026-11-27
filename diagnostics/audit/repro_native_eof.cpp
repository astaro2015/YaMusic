// Deterministic interleaving of the 0.18.22 callback and producer.
// Uses production PcmRing, not a real PortAudio callback or device.
// Exit 0 means the audit finding was reproduced, NOT that playback passed.
#include "../../src/NativeAudio/PcmRing.h"
#include <array>
#include <cassert>
#include <iostream>
int main() {
    NativeAudio::PcmRing ring(8, 2);
    const std::array<unsigned char,2> first{1,2}, last{3,4};
    std::array<unsigned char,4> output{};
    std::atomic<bool> eof{false};
    assert(ring.push(first,1)==1);
    // Consumer took a partial callback block and padded its remainder.
    const auto n=ring.pull(output,2);
    assert(n==1 && output[0]==1 && output[1]==2 && output[2]==0 && output[3]==0);
    // Producer runs before the consumer checks EOF, adds final audio and ends.
    assert(ring.push(last,1)==1);
    eof.store(true,std::memory_order_release);
    // Same predicates as NativeOutputMain.cpp, Output::callback.
    const bool counted=*n<2 && !eof.load(std::memory_order_acquire);
    const bool complete=eof.load(std::memory_order_acquire) && ring.available()==0;
    assert(!counted && !complete && ring.available()==1);
    assert(ring.pull(output,2)==1 && output[0]==3 && output[1]==4);
    std::cout << "REPRODUCED: silence before final PCM, missing-frame counter unchanged.\n";
}
