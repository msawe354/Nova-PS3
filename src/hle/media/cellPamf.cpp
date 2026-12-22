#include "hle/HLEModule.hpp"
#include "hle/media/PamfReaderSupport.hpp"
#include "media/PamfExtent.hpp"
#include "memory/GuestSpan.hpp"
#include <array>
#include <optional>

namespace nova {
namespace {
using WriteSpan=GuestSpan<MemoryManager::Write>;
void put_u64(Ppu& p,const WriteSpan& out,uint64_t value) {
    unsigned used=0;
    out.write(p,[&](auto part) {
        for(auto& b:part) b=uint8_t(value>>(56-8*used++));
        return true;
    });
}
enum class Query { Header, Both, HeaderWithFlags };
uint32_t sizes(Ppu& p,Query query) {
    constexpr uint32_t bad_argument=0x80610503;
    std::array<uint8_t,16> prefix;
    try {
        GuestSpan<MemoryManager::Read> input(p,p.gpr[3],prefix.size());
        size_t pos=0;
        input.read(p,[&](auto part) {
            std::copy(part.begin(),part.end(),prefix.begin()+pos);
            pos+=part.size();
        });
        media::PamfExtent extent;
        switch(media::pamf_extent(prefix,p.gpr[4],extent)) {
        case media::PamfExtentStatus::Type: return 0x80610504;
        case media::PamfExtentStatus::Version: return 0x80610505;
        case media::PamfExtentStatus::Size: return 0x80610502;
        case media::PamfExtentStatus::Ok: break;
        }
        auto offset_out=p.gpr[5];
        if(query==Query::HeaderWithFlags) {
            const auto flags=p.gpr[5];
            if(flags & ~uint64_t(3)) return bad_argument; // supported attributes only
            offset_out=p.gpr[6];
            if(flags&2) {
                // The size word excludes itself. Entry-point tables and
                // sector padding follow the end of the sequence metadata.
                GuestSpan<MemoryManager::Read> size_field(p,p.gpr[3]+0x50,4);
                uint64_t n=0;
                size_field.read(p,[&](auto part){for(auto b:part) n=(n<<8)|b;});
                const uint64_t min=0x54+n;
                if(min>extent.offset) return 0x80610502;
                extent.offset=min;
            }
        }
        // Resolve both destinations first: a bad second pointer must not
        // partially write or invalidate a reservation at the first.
        std::optional<WriteSpan> offset,data;
        if(offset_out) offset.emplace(p,offset_out,8);
        if(query==Query::Both && p.gpr[6]) data.emplace(p,p.gpr[6],8);
        if(offset) put_u64(p,*offset,extent.offset);
        if(data) put_u64(p,*data,extent.bytes);
        return 0;
    } catch(const std::out_of_range&) {return bad_argument;}
}
}
uint32_t write_pamf_filter(Ppu& p,uint8_t type,uint8_t channel,uint64_t address) {
    constexpr uint32_t invalid=0x80610503;
    if(channel>=16 || (type!=0 && type!=1 && type!=3)) return invalid;
    std::array<uint8_t,16> raw{};
    // All four fields are BE u32. AVC and MPEG-2 share video PES IDs; the
    // first supplemental field distinguishes their decoder configuration.
    raw[3]=type==3?0xbd:uint8_t(0xe0|channel);
    raw[7]=type==3?uint8_t(0x40|channel):0;
    raw[11]=type==0?1:0;
    try {
        WriteSpan out(p,address,raw.size());
        size_t at=0;
        out.write(p,[&](auto part) {
            std::copy_n(raw.begin()+at,part.size(),part.begin());
            at+=part.size();return true;
        });
        return 0;
    } catch(const std::out_of_range&) {return invalid;}
}
HostCall pamf_reader_function(uint32_t nid);
HostCall pamf_function(uint32_t nid) {
    switch(nid) {
    case 0x01067e22: return [](Ppu& p){p.gpr[3]=write_pamf_filter(p,uint8_t(p.gpr[3]),uint8_t(p.gpr[4]),p.gpr[5]);};
    case 0xca8181c1: return [](Ppu& p){p.gpr[3]=sizes(p,Query::Header);};
    case 0x44f5c9e3: return [](Ppu& p){p.gpr[3]=sizes(p,Query::Both);};
    case 0x90fc9a59: return [](Ppu& p){p.gpr[3]=sizes(p,Query::HeaderWithFlags);};
    default: return pamf_reader_function(nid);
    }
}
}
