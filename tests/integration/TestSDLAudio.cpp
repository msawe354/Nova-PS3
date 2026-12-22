#include "audio/AudioTiming.hpp"
#include "audio/AudioSink.hpp"
#include "hle/HLEModule.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <thread>

namespace {
void check(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}
}
int main(int argc,char** argv) try {
    using namespace nova;
    check(argc==2 || argc==3,"expected SDL output file and optional mode");
    const std::string_view mode=argc==3?argv[2]:"";
    if(mode=="--verify-elf") {
        std::ifstream in(argv[1],std::ios::binary|std::ios::ate);
        const auto bytes=in.tellg();
        check(bytes>=4 && bytes<=2*1024*1024 && bytes%4==0,"invalid ELF playback capture");
        std::vector<int16_t> pcm(size_t(bytes)/2);
        in.seekg(0);in.read(reinterpret_cast<char*>(pcm.data()),bytes);check(bool(in),"short ELF capture");
        size_t impulses=0;
        for(size_t i=0;i<pcm.size();++i) if(pcm[i]) {
            check(i%2==0 && pcm[i]==32767,"wrong ELF impulse channel or value");
            ++impulses;
        }
        check(impulses==1,"missing or duplicated guest ELF impulse");
        std::cout<<"PPC ELF queued one full-scale left impulse, SDL device recorded it exactly once\n";
        return 0;
    }
    Ppu p(4*65536);p.pages.clear();p.pages.map(0,65536,6);
    auto call=[&](uint32_t nid,uint32_t a=0,uint32_t b=0) {
        auto fn=resolve_hle("cellAudio",nid);check(fn!=nullptr,"missing audio import");
        p.gpr[3]=a;p.gpr[4]=b;fn(p);return p.gpr[3];
    };
    p.gpr[3]=0x11;resolve_hle("cellSysmodule",0x32267a31)(p);
    check(!p.gpr[3] && !call(0x0b168f92),"audio init failed");
    p.store(260,2);p.store(268,8);
    check(!call(0xcd7bc431,256,128) && !call(0x74a66af0,0,512),"open stereo ring failed");
    const uint32_t pcm=p.load(540);
    std::array<int16_t,3*512> expected;
    for(unsigned block=0;block<3;++block) {
        for(unsigned j=0;j<512;++j) {
            // Distinguish L/R swap, stale blocks, sign, sample width and order.
            const float input=(j%2?-1.f:1.f)*float(1+((j/2+block*13)%61))/64.f;
            expected[block*512+j]=int16_t(std::lround(input*32767));
            p.store(pcm+block*2048+j*4,std::bit_cast<uint32_t>(input));
        }
    }
    if(mode=="--unavailable") {
        check(call(0x89be28f2)==0x80310702 && !p.sysutil.audio.ports[0].started && !p.sysutil.audio.sink,
              "unavailable device reported started");
        check(!call(0xca5ac370),"could not clean up after unavailable device");
        return 0;
    }
    check(!call(0x89be28f2) && p.sysutil.audio.sink!=nullptr,"SDL output did not start");
    if(mode=="--pressure") {
        auto start=p.sysutil.audio.ports[0].started;
        for(unsigned n=1;n<=200;++n) advance_audio(p,start+16000*n);
        auto stats=p.sysutil.audio.sink->queue_stats();
        check(stats && stats->accepted && stats->dropped && stats->accepted+stats->dropped==600 &&
              stats->peak_bytes<=2*sizeof(StereoBlock) && p.sysutil.audio.ports[0].consumed==600,
              "producer blocked, lost accounting or exceeded SDL queue cap");
        check(!call(0xca5ac370),"cleanup after queue pressure failed");
        std::cout << "slow SDL device: " << stats->accepted << " accepted, " << stats->dropped
                  << " dropped, high-water " << stats->peak_bytes << " bytes; guest advanced 600 blocks\n";
        return 0;
    }
    advance_audio(p,p.sysutil.audio.ports[0].started+16000);
    std::this_thread::sleep_for(std::chrono::milliseconds(160)); // allows the SDL device to consume the queue
    check(!call(0xca5ac370) && !p.sysutil.audio.sink,"audio quit did not close device");

    std::ifstream file(argv[1],std::ios::binary|std::ios::ate);
    const auto n=file.tellg();check(n>=std::streamoff(sizeof(expected)) && n<=2*1024*1024 &&
        n%2==0,"SDL output missing or wrong length");
    std::vector<int16_t> samples(size_t(n)/2);
    file.seekg(0);file.read(reinterpret_cast<char*>(samples.data()),n);check(bool(file),"short audio capture");
    auto it=std::search(samples.begin(),samples.end(),expected.begin(),expected.end());
    check(it!=samples.end() && ((it-samples.begin())%2)==0,"SDL did not play the guest PCM in order");
    check(std::all_of(samples.begin(),it,[](int16_t s){return s==0;}) &&
          std::all_of(it+expected.size(),samples.end(),[](int16_t s){return s==0;}),
          "unexpected output outside the three guest blocks");
    std::cout<<"SDL disk device played 768 stereo frames, all 1536 signed samples match guest PCM\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
