#include "../fixtures/AvcSetupFixture.hpp"
#include "hle/media/VdecMemory.hpp"
#include "media/AvcAnnexBUnits.hpp"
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
    check(argc==6,"expected AVC, reference AU sizes, display positions, YUV and read bound");
    const auto max_read=std::stoul(argv[5]);check(max_read>0,"invalid read chunk");
    if(max_read==1) {
        VideoDecoder invalid_setup(VideoCodec::AvcAnnexB,[](Yuv420Picture){throw std::logic_error("spurious setup picture");});
        bool rejected=false;
        // Framed PPS with no SPS to reference must not be acknowledged as valid.
        try {invalid_setup.push({{}, {}, {0,0,1,0x68,0xc0}});}
        catch(const std::runtime_error&) {rejected=true;}
        check(rejected,"invalid standalone AVC configuration accepted");
        VideoDecoder bounded(VideoCodec::AvcAnnexB,[](Yuv420Picture){throw std::logic_error("oversized setup picture");});
        VideoAccessUnit oversized;oversized.bytes={0,0,1,0x67,0x4d};oversized.bytes.resize(256*1024+1);
        rejected=false;
        try {bounded.push(oversized);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected,"oversized standalone AVC configuration accepted");
    }
    std::ifstream input(argv[1],std::ios::binary),sizes(argv[2]),positions(argv[3]),
                  reference(argv[4],std::ios::binary);
    check(input && sizes && positions && reference,"missing AVC fixture input");
    std::vector<uint64_t> offsets;
    for(std::string line;std::getline(positions,line);)
        if(line.starts_with("pkt_pos=")) offsets.push_back(std::stoull(line.substr(8)));
    check(offsets.size()==18 && !std::is_sorted(offsets.begin(),offsets.end()),"missing AVC reordering");
    AvcAnnexBUnits native([&](std::span<uint8_t> out) {
        input.read(reinterpret_cast<char*>(out.data()),std::streamsize(std::min<size_t>(out.size(),max_read)));
        check(!input.bad(),"AVC read failed");
        return size_t(input.gcount());
    });
    auto coded=offsets;std::sort(coded.begin(),coded.end());
    auto dts=[&](uint64_t pos)->std::optional<uint64_t>{
        const auto i=std::find(coded.begin(),coded.end(),pos)-coded.begin();
        if(i==0)return 0;
        if(i%3==0)return {};
        return (1ULL<<32)+3600*i;
    };
    Ppu p(131072);
    constexpr uint32_t au=0x100,format=0x140,payload=0x1000,pixels=0x10000;
    p.store(au,payload);
    for(unsigned off:{8u,12u,16u,20u}) p.store(au+off,UINT32_MAX);
    p.store(format,3);p.store(format+4,1);
    size_t frames=0,au_count=0;
    VideoDecoder decoder(VideoCodec::AvcAnnexB,[&](Yuv420Picture pic) {
        check(frames<offsets.size() && pic.width==128 && pic.height==72 && !pic.pts,
              "unexpected AVC picture metadata");
        if(VideoDecoder::supports_user_data()) {
            check(pic.user_data==offsets[frames],"wrong AVC source AU");
            check(pic.source_clocks && !pic.source_clocks->pts && pic.source_clocks->dts==dts(offsets[frames]),
                  "lost original AVC AU DTS or inherited setup timestamps");
        } else check(!pic.source_clocks,"fabricated original AVC clocks");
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
    while(auto unit=native.next()) {
        std::string line;
        while(std::getline(sizes,line) && !line.starts_with("size=")) {}
        check(line.starts_with("size="),"extra native AU");
        const auto n=unit->bytes.size();
        check(n==std::stoul(line.substr(5)) && n && n<=pixels-payload,"wrong native AVC AU boundary");
        std::copy(unit->bytes.begin(),unit->bytes.end(),p.memory.begin()+payload);
        p.store(au+4,uint32_t(n));p.store(au+24,uint32_t(pos>>32));p.store(au+28,uint32_t(pos));
        auto t=dts(pos).value_or(UINT64_MAX);
        p.store(au+16,uint32_t(t));p.store(au+20,uint32_t(t>>32));
        auto packet=read_vdec_au(p,au);
        if(pos==0 && max_read==37) {
            auto parts=avc_test::split_setup(packet.unit.bytes);
            decoder.push({123456u,10000u,std::move(parts.setup)},
                         VideoDecoder::supports_user_data()?std::optional<uint64_t>(UINT64_MAX):std::nullopt);
            check(frames==0,"initial AVC parameter sets emitted a phantom frame");
            packet.unit.bytes=std::move(parts.picture);
        }
        decoder.push(packet.unit,VideoDecoder::supports_user_data()?std::optional(packet.user_data):std::nullopt);
        pos+=n;++au_count;
    }
    for(std::string extra;std::getline(sizes,extra);) check(!extra.starts_with("size="),"missing native AU");
    check(!native.next(),"AVC EOF not stable");
    const auto ready=frames;decoder.finish();
    check(au_count==18 && frames==18 && ready<frames && input.peek()==EOF && reference.peek()==EOF,
          "lost AVC input, trailing YUV or no delayed picture drained");
    std::cout<<"native Annex B reads <= "<<max_read<<" bytes, 18 H.264 Main pictures, "<<frames-ready<<" drained, 248832 guest YUV bytes match\n";
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
