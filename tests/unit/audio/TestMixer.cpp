#include "audio/AudioSink.hpp"
#include "cpu/ppu/PPU.hpp"
#include <bit>
#include <iostream>
#include <limits>

namespace nova {void advance_audio(Ppu&,uint64_t);}
namespace {
class Capture final : public nova::AudioSink {
public:
    std::vector<nova::StereoBlock> blocks;
    void submit(const nova::StereoBlock& pcm) override {blocks.push_back(pcm);}
};
void check(bool ok,const char* msg) {if(!ok) throw std::runtime_error(msg);}
}
int main() try {
    nova::Ppu p(3*131072);
    auto& audio=p.sysutil.audio;
    auto sink=std::make_shared<Capture>();
    audio.sink=sink;
    audio.downmix=1;
    constexpr unsigned stereo=65536,surround=131072;
    audio.ports[0]={stereo,2,8,8*2048,1.f,1,0,7};
    audio.ports[1]={surround,8,8,8*8192,0.5f,5335,0,0};
    auto write=[&](uint32_t addr,float sample) {p.store(addr,std::bit_cast<uint32_t>(sample));};
    const auto old=stereo+128+2048*7;
    const auto next=stereo+128;
    const auto recent=surround+128;
    write(old,0.25f);write(old+4,-0.25f);
    write(old+8,3.f);write(old+12,-3.f);
    write(next,0.5f);write(next+4,0.5f);
    write(next+8,std::numeric_limits<float>::quiet_NaN());
    write(next+12,std::numeric_limits<float>::infinity());
    constexpr std::array channels={1.f,-1.f,0.5f,0.f,0.5f,-0.5f,0.5f,-0.5f};
    for(unsigned c=0;c<channels.size();++c) write(recent+4*c,channels[c]);

    nova::advance_audio(p,10669);
    check(sink->blocks.size()==2,"unexpected due block count");
    const auto& first=sink->blocks[0];
    const auto& second=sink->blocks[1];
    check(first[0]==8192 && first[1]==-8192 && first[2]==32767 && first[3]==-32767,
          "stereo PCM, normalization or ring order incorrect");
    check(second[0]==32767 && second[1]==-4096 && !second[2] && !second[3],
          "late surround mix, clipping or nonfinite input incorrect");
    check(!p.load(old) && !p.load(next) && !p.load(recent) &&
          p.load(stereo+4)==1 && p.load(surround+4)==1,
          "ring slots not cleared or read indices incorrect");
    nova::advance_audio(p,10669);
    check(sink->blocks.size()==2,"same wall time consumed twice");
    nova::advance_audio(p,10669+16*5334);
    check(sink->blocks.size()==10,"stall must not replay more than one ring");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
