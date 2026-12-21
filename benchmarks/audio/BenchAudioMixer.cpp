#include "audio/AudioSink.hpp"
#include "cpu/ppu/PPU.hpp"
#include <chrono>
#include <iostream>

namespace nova {void advance_audio(Ppu&,uint64_t);}
namespace {
struct Counter final : nova::AudioSink {
    unsigned blocks{};
    int64_t checksum{};
    void submit(const nova::StereoBlock& pcm) override {++blocks;checksum+=pcm[0];}
};
}
int main() {
    constexpr unsigned rounds=1000,bytes=8*8*256*sizeof(float);
    for(bool output:{false,true}) {
        nova::Ppu p(9*131072);
        auto sink=std::make_shared<Counter>();
        auto& audio=p.sysutil.audio;
        if(output) audio.sink=sink;
        audio.downmix=1;
        for(unsigned i=0;i<audio.ports.size();++i)
            audio.ports[i]={131072*(1+i),8,8,bytes,0.2f,1,0,0};
        using Clock=std::chrono::steady_clock;
        Clock::duration work{};
        for(unsigned i=1;i<=rounds;++i) {
            // Keep PCM nonzero but exclude synthetic producer work from timing.
            for(auto& port:audio.ports) {
                for(unsigned j=0;j<3;++j)
                    p.store(port.base+128+8192*((port.index+j)%8),std::bit_cast<uint32_t>(0.25f));
            }
            const auto start=Clock::now();
            nova::advance_audio(p,1+16000ull*i);
            work+=Clock::now()-start;
        }
        if((output && (sink->blocks!=rounds*3 || sink->checksum!=39321000)) ||
           audio.ports[0].consumed!=rounds*3) return 1;
        std::cout<<(output?"8-channel mixer":"silent ring")<<": "
                 <<std::chrono::duration<double,std::milli>(work).count()<<" ms/"<<rounds*3<<" blocks\n";
    }
}
