#include "hle/media/VdecMemory.hpp"
#include "cpu/ppu/PPU.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace nova;
using namespace nova::media;
namespace {
void check(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}
}
int main(int argc,char** argv) try {
    check(argc==5,"expected generated AVC, AU sizes, display offsets and YUV reference");
    std::ifstream input(argv[1],std::ios::binary),sizes(argv[2]),positions(argv[3]),
                  reference(argv[4],std::ios::binary);
    check(input && sizes && positions && reference,"missing AVC fixture input");
    std::vector<uint64_t> offsets;
    for(std::string line;std::getline(positions,line);)
        if(line.starts_with("pkt_pos=")) offsets.push_back(std::stoull(line.substr(8)));
    check(offsets.size()==18 && !std::is_sorted(offsets.begin(),offsets.end()),"missing AVC reordering");
    Ppu p(131072);
    constexpr uint32_t au=0x100,format=0x140,payload=0x1000,pixels=0x10000;
    p.store(au,payload);
    for(unsigned off:{8u,12u,16u,20u}) p.store(au+off,UINT32_MAX);
    p.store(format,3);p.store(format+4,1);
    size_t frames=0,au_count=0;
    VideoDecoder decoder(VideoCodec::AvcAnnexB,[&](Yuv420Picture pic) {
        check(frames<offsets.size() && pic.width==128 && pic.height==72 && !pic.pts,
              "unexpected AVC picture metadata");
        if(VideoDecoder::supports_user_data()) check(pic.user_data==offsets[frames],"wrong AVC source AU");
        const size_t n=128*72*3/2;
        check(pic.samples.size()==n,"wrong AVC plane dimensions");
        write_vdec_picture(p,format,pixels,pic);
        std::vector<uint8_t> want(n);
        reference.read(reinterpret_cast<char*>(want.data()),std::streamsize(n));
        check(size_t(reference.gcount())==n &&
              std::equal(want.begin(),want.end(),p.memory.begin()+pixels),"wrong guest AVC samples");
        ++frames;
    });
    uint64_t pos=0;
    for(std::string line;std::getline(sizes,line);) {
        if(!line.starts_with("size=")) continue;
        const auto n=std::stoul(line.substr(5));
        check(n && n<=pixels-payload,"invalid size from test oracle");
        input.read(reinterpret_cast<char*>(p.memory.data()+payload),std::streamsize(n));
        check(size_t(input.gcount())==n,"truncated fixture");
        p.store(au+4,uint32_t(n));p.store(au+24,uint32_t(pos>>32));p.store(au+28,uint32_t(pos));
        auto packet=read_vdec_au(p,au);
        decoder.push(packet.unit,VideoDecoder::supports_user_data()?std::optional(packet.user_data):std::nullopt);
        pos+=n;++au_count;
    }
    const auto ready=frames;decoder.finish();
    check(au_count==18 && frames==18 && ready<frames && input.peek()==EOF && reference.peek()==EOF,
          "lost AVC input, trailing YUV or no delayed picture drained");
    std::cout<<"18 H.264 Main pictures, "<<frames-ready<<" drained, 248832 guest YUV bytes match\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
