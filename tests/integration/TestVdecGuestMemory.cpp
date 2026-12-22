#include "hle/media/VdecMemory.hpp"
#include "cpu/ppu/PPU.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace nova;
using namespace nova::media;
namespace {
void require(bool ok, const char* msg) { if(!ok) throw std::runtime_error(msg); }
template<class E, class F> void rejects(F f) {
    try { f(); } catch(const E&) { return; }
    throw std::runtime_error("accepted invalid guest operation");
}
}
int main(int argc, char** argv) try {
    require(argc == 4, "expected generated MPEG-2 PS, reference YUV and display order");
    std::ifstream ps(argv[1], std::ios::binary), oracle(argv[2], std::ios::binary);
    require(bool(ps) && bool(oracle), "missing generated input");
    std::ifstream positions(argv[3]);
    std::vector<uint64_t> display;
    for(std::string line; std::getline(positions,line);)
        if(line.starts_with("pkt_pos=")) display.push_back(std::stoull(line.substr(8)));
    require(display.size()==25 && !std::is_sorted(display.begin(),display.end()),
            "fixture must actually reorder B pictures");
    // Distinguish a present zero, an absent tag, a top-bit-set tag and all ones.
    auto tag = [&](uint64_t es_pos) -> std::optional<uint64_t> {
        if(es_pos==display[0]) return 0;
        if(es_pos==display[3]) return {};
        if(es_pos==display[10]) return UINT64_MAX;
        return 0xcdefabcd00000000ULL | es_pos;
    };
    const bool tagged = Mpeg2Decoder::supports_user_data();
    MpegProgramStream demux([&](std::span<uint8_t> to) {
        ps.read(reinterpret_cast<char*>(to.data()), std::streamsize(to.size()));
        require(!ps.bad(), "read failed");
        return size_t(ps.gcount());
    });
    Mpeg2AccessUnits units(demux, 0xe0);
    constexpr uint32_t seg = 65536, base = 0x30000000, au = 4*seg, format = au+64;
    constexpr uint32_t input = base+seg-16, output = base+3*seg-32;
    Ppu p(5*seg);
    // Four consecutive virtual slices with deliberately unordered host backing.
    const std::array<uint32_t,4> backing{2*seg,0,3*seg,seg};
    for(uint32_t i=0;i<4;++i) {
        p.vm.objects.emplace(i+1, VirtualAddressSpace::Object{backing[i],seg,seg,base+i*seg});
        p.vm.mappings.emplace(base+i*seg, i+1);
    }
    const auto phys = [&](uint32_t addr) { return backing[(addr-base)/seg]+(addr-base)%seg; };
    p.store(au, input);
    for(unsigned off : {8u,12u,16u,20u}) p.store(au+off, UINT32_MAX);
    p.store(format, 3); p.store(format+4, 1); p.store(format+8, 0xff000000);

    unsigned frames=0, packets=0;
    uint64_t position=0;
    Mpeg2Decoder decoder([&](Yuv420Picture picture) {
        require(!picture.pts, "missing guest PTS invented");
        require(picture.width==98 && picture.height==66, "fixture dimensions changed");
        require(frames<display.size(), "extra decoded picture");
        require(picture.user_data==(tagged ? tag(display[frames]) : std::nullopt),
                "output picture has wrong AU tag");
        const size_t n=picture.samples.size();
        // Failed preflight of a later mapping may neither alter the first
        // segment nor invalidate a CPU reservation on that segment.
        p.memory[phys(output-1)]=0xa1; p.memory[phys(output+uint32_t(n))]=0xa2;
        std::fill_n(p.memory.data()+phys(output),32,0x5a);
        auto ticket=p.reservations.reserve(phys(output),p.memory);
        p.vm.objects.at(4).read_only=true;
        rejects<std::out_of_range>([&]{ write_vdec_picture(p,format,output,picture); });
        require(ticket->valid && std::all_of(p.memory.begin()+phys(output),
            p.memory.begin()+phys(output)+32, [](auto b){return b==0x5a;}), "partial output");
        p.vm.objects.at(4).read_only=false;
        p.store(format, 0);
        rejects<std::invalid_argument>([&]{ write_vdec_picture(p,format,output,picture); });
        require(ticket->valid, "unsupported pixel format wrote guest RAM");
        p.store(format, 3);
        write_vdec_picture(p,format,output,picture);
        require(!ticket->valid && p.memory[phys(output-1)]==0xa1 &&
            p.memory[phys(output+uint32_t(n))]==0xa2, "incorrect guest write bounds");
        std::vector<uint8_t> want(n);
        oracle.read(reinterpret_cast<char*>(want.data()),std::streamsize(n));
        require(size_t(oracle.gcount())==n, "missing oracle frame");
        for(uint32_t j=0;j<n;++j) require(p.memory[phys(output+j)]==want[j], "guest pixel mismatch");
        ++frames;
    });
    while(auto unit=units.next()) {
        require(unit->bytes.size()>16 && unit->bytes.size()<seg, "unexpected fixture AU size");
        p.store(au+4, uint32_t(unit->bytes.size()));
        for(uint32_t j=0;j<unit->bytes.size();++j) p.memory[phys(input+j)]=unit->bytes[j];
        auto input_tag=tag(position);
        const uint64_t data=input_tag.value_or(0);
        p.store(au+24,uint32_t(data>>32));p.store(au+28,uint32_t(data));
        auto guest=read_vdec_au(p,au);
        require(guest.user_data==data && guest.unit.bytes==unit->bytes &&
                !guest.unit.pts && !guest.unit.dts, "incorrect guest AU descriptor");
        p.memory[phys(input)]^=0xff; // snapshots must not alias guest memory
        decoder.push(guest.unit, tagged && input_tag ? std::optional(guest.user_data) : std::nullopt);
        position+=unit->bytes.size();
        ++packets;
    }
    decoder.finish();
    require(oracle.peek()==std::char_traits<char>::eof() && frames==25 && packets==25,
            "missing/extra pictures or access units");
    p.store(au+8,0);
    rejects<std::invalid_argument>([&]{ read_vdec_au(p,au); });
    p.store(au+8,UINT32_MAX); p.store(au+4,17); p.store(au,UINT32_MAX-7);
    rejects<std::out_of_range>([&]{ read_vdec_au(p,au); });
    if(tagged) std::cout << "25 output AU tags match FFprobe display-order offsets, including delayed output\n";
    else std::cout << "tag propagation not available in these FFmpeg headers; untagged decode only\n";
    std::cout << "25 guest AU snapshots; 25 scatter-written pictures match reference; no partial writes\n";
    return 0;
} catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
