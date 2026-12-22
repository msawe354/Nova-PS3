#include "audio/AudioSink.hpp"
#include "cpu/ppu/PPU.hpp"
#include <iostream>

namespace {
struct Capture : nova::AudioSink {
    std::vector<nova::StereoBlock> pcm;
    void submit(const nova::StereoBlock& block) override {pcm.push_back(block);}
};
}
int main() try {
    using namespace nova;
    Ppu p(131072);
    auto sink=std::make_shared<Capture>();
    p.sysutil.audio.sink=sink;
    p.sysutil.audio.initialized=true;
    auto start=thread_clock();
    p.sysutil.audio.ports[0]={65536,2,8,16384,1.f,start,0,0};
    p.store(65536+128,0x3f800000); // +1.0 on left, silence on right
    p.deadline=start+16050; // Timer wait; no audio subscribers of any kind.
    if(!p.threads.schedule(p) || sink->pcm.size()<3 || sink->pcm.front()[0]!=32767 ||
       sink->pcm.front()[1] || p.load(65536+128)) return 1;

    // An output device must not keep a deadlocked guest alive indefinitely.
    p.deadline=0;p.condition=1;
    try {p.threads.schedule(p);return 2;}
    catch(const std::runtime_error& e) {
        if(std::string_view(e.what())!="no runnable guest PPU thread") return 3;
    }
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 4;}
