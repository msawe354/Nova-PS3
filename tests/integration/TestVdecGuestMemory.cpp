#include "hle/media/VdecMemory.hpp"
#include "media/Mpeg2Decoder.hpp"
#include "cpu/ppu/PPU.hpp"
#include "../fixtures/VdecScanoutGuest.hpp"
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
    require(argc == 6, "expected generated MPEG-2 PS, reference YUV and display order");
    std::ifstream ps(argv[1], std::ios::binary), oracle(argv[2], std::ios::binary);
    require(bool(ps) && bool(oracle), "missing generated input");
    std::ifstream positions(argv[3]);
    std::array<std::ifstream,2> rgb{std::ifstream(argv[4],std::ios::binary),
                                    std::ifstream(argv[5],std::ios::binary)};
    size_t matrix_differences=0;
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
    auto pts=[&](uint64_t pos)->std::optional<uint64_t>{
        auto it=std::find(display.begin(),display.end(),pos);
        require(it!=display.end(),"AU not in reference packet order");
        const auto i=static_cast<unsigned>(it-display.begin());
        if(i==0)return 0; // a valid timestamp, not the all-ones sentinel
        if(i==3)return {};
        if(i==24)return (1ULL<<33)-1; // low word all ones is not itself invalid
        return (1ULL<<32)+3600*i;
    };
    const bool tagged = Mpeg2Decoder::supports_user_data();
    auto coded=display;std::sort(coded.begin(),coded.end());
    auto dts=[&](uint64_t pos)->std::optional<uint64_t>{
        const auto i=std::find(coded.begin(),coded.end(),pos)-coded.begin();
        if(i==0)return 0;
        if(i%5==0)return {};
        if(i==24)return (1ULL<<33)-1;
        return (1ULL<<32)+3000*i;
    };
    MpegProgramStream demux([&](std::span<uint8_t> to) {
        ps.read(reinterpret_cast<char*>(to.data()), std::streamsize(to.size()));
        require(!ps.bad(), "read failed");
        return size_t(ps.gcount());
    });
    Mpeg2AccessUnits units(demux, 0xe0);
    constexpr uint32_t seg = 65536, base = 0x30000000, au = 4*seg, format = au+64;
    constexpr uint32_t input = base+seg-16, output = base+3*seg-128;
    Ppu p=vdec_test::load_guest();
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
        require(picture.width==98 && picture.height==66, "fixture dimensions changed");
        require(frames<display.size(), "extra decoded picture");
        require(picture.pts==pts(display[frames]),"wrong guest PTS on a reordered or delayed picture");
        require(picture.user_data==(tagged ? tag(display[frames]) : std::nullopt),
                "output picture has wrong AU tag");
        if(tagged) require(picture.source_clocks && picture.source_clocks->pts==pts(display[frames]) &&
                           picture.source_clocks->dts==dts(display[frames]),"lost original reordered MPEG AU PTS/DTS");
        else require(!picture.source_clocks,"fabricated original MPEG AU clocks");
        const size_t n=picture.samples.size();
        // Failed preflight of a later mapping may neither alter the first
        // segment nor invalidate a CPU reservation on that segment.
        p.memory[phys(output-1)]=0xa1; p.memory[phys(output+uint32_t(n))]=0xa2;
        std::fill_n(p.memory.data()+phys(output),128,0x5a);
        auto ticket=p.reservations.reserve(phys(output),p.memory);
        rejects<std::invalid_argument>([&]{ write_vdec_picture(p,format,output+4,picture); });
        require(ticket->valid && std::all_of(p.memory.begin()+phys(output),
            p.memory.begin()+phys(output)+128, [](auto b){return b==0x5a;}),
            "unaligned output altered memory");
        p.vm.objects.at(4).read_only=true;
        rejects<std::out_of_range>([&]{ write_vdec_picture(p,format,output,picture); });
        require(ticket->valid && std::all_of(p.memory.begin()+phys(output),
            p.memory.begin()+phys(output)+128, [](auto b){return b==0x5a;}), "partial output");
        p.vm.objects.at(4).read_only=false;
        p.store(format,2);
        if(!frames) {
            Yuv420Picture odd{3,2,{},std::vector<uint8_t>(10),false,{}};
            rejects<std::invalid_argument>([&]{write_vdec_picture(p,format,output,odd);});
            require(ticket->valid,"unsupported odd-width UYVY wrote guest RAM");
        }
        p.store(format, 4);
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
        const uint32_t pixels=picture.width*picture.height, rgb_bytes=pixels*4;
        std::vector<uint8_t> prev;
        for(unsigned matrix=0;matrix<2;++matrix) {
            std::vector<uint8_t> ref(rgb_bytes);
            rgb[matrix].read(reinterpret_cast<char*>(ref.data()),rgb_bytes);
            require(rgb[matrix].gcount()==rgb_bytes,"short RGB reference");
            if(matrix) for(unsigned j=0;j<rgb_bytes;++j) matrix_differences+=prev[j]!=ref[j];
            prev=ref;
            for(unsigned type=0;type<2;++type) {
                const uint8_t alpha=uint8_t(7+frames+type);
                p.store(format,type); p.store(format+4,matrix); p.store(format+8,uint32_t(alpha)<<24);
                p.memory[phys(output-1)]=0xa1; p.memory[phys(output+rgb_bytes)]=0xa2;
                write_vdec_picture(p,format,output,picture);
                require(p.memory[phys(output-1)]==0xa1 && p.memory[phys(output+rgb_bytes)]==0xa2,
                        "incorrect RGB output bounds");
                if(matrix==1 && type==0) {
                    auto displayed=ref;
                    for(unsigned j=0;j<pixels;++j) displayed[4*j]=alpha;
                    vdec_test::submit(p,output,picture.width,picture.height,frames,displayed);
                }
                for(unsigned j=0;j<pixels;++j) {
                    const auto pos=output+4*j;
                    require(p.memory[phys(pos+(type?3:0))]==alpha,"incorrect supplied alpha");
                    for(unsigned c=0;c<3;++c)
                        require(p.memory[phys(pos+(type?0:1)+c)]==ref[4*j+1+c], "RGB channel mismatch");
                }
            }
        }
        p.store(format,3); p.store(format+4,1);
        ++frames;
    });
    while(auto unit=units.next()) {
        require(unit->bytes.size()>16 && unit->bytes.size()<seg, "unexpected fixture AU size");
        p.store(au+4, uint32_t(unit->bytes.size()));
        for(uint32_t j=0;j<unit->bytes.size();++j) p.memory[phys(input+j)]=unit->bytes[j];
        auto input_tag=tag(position);
        const uint64_t data=input_tag.value_or(0);
        p.store(au+24,uint32_t(data>>32));p.store(au+28,uint32_t(data));
        const auto input_pts=pts(position);
        const auto input_dts=dts(position);
        auto store_ts=[&](unsigned offset,std::optional<uint64_t> t){
            auto value=t.value_or(UINT64_MAX);
            p.store(au+offset,uint32_t(value));p.store(au+offset+4,uint32_t(value>>32));
        };
        store_ts(8,input_pts);store_ts(16,input_dts);
        auto guest=read_vdec_au(p,au);
        require(guest.user_data==data && guest.unit.bytes==unit->bytes &&
                guest.unit.pts==input_pts && guest.unit.dts==input_dts, "incorrect guest AU descriptor");
        p.memory[phys(input)]^=0xff; // snapshots must not alias guest memory
        decoder.push(guest.unit, tagged && input_tag ? std::optional(guest.user_data) : std::nullopt);
        position+=unit->bytes.size();
        ++packets;
    }
    decoder.finish();
    require(oracle.peek()==std::char_traits<char>::eof() && frames==25 && packets==25,
            "missing/extra pictures or access units");
    require(matrix_differences>0 && rgb[0].peek()==std::char_traits<char>::eof()
            && rgb[1].peek()==std::char_traits<char>::eof(), "color matrix has no effect or extra pixels");
    std::cout << "25 PPC guest FIFO flips, alternating buffers, exact color scanouts and 0 triangle draws\n";
    std::cout << "BT.601/BT.709, ARGB/RGBA: every RGB byte and guest alpha matched across 25 frames\n";
    p.store(au+8,0);p.store(au+12,2);
    rejects<std::invalid_argument>([&]{ read_vdec_au(p,au); });
    p.store(au+8,UINT32_MAX);p.store(au+12,UINT32_MAX); p.store(au+4,17); p.store(au,UINT32_MAX-7);
    rejects<std::out_of_range>([&]{ read_vdec_au(p,au); });
    if(tagged) std::cout << "25 output AU tags match FFprobe display-order offsets, including delayed output\n";
    else std::cout << "tag propagation not available in these FFmpeg headers; untagged decode only\n";
    std::cout << "25 guest AU snapshots; 25 scatter-written pictures match reference; no partial writes\n";
    return 0;
} catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
