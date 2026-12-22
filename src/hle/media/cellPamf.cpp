#include "hle/HLEModule.hpp"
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
uint32_t sizes(Ppu& p,bool both) {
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
        // Resolve both destinations first: a bad second pointer must not
        // partially write or invalidate a reservation at the first.
        std::optional<WriteSpan> offset,data;
        if(p.gpr[5]) offset.emplace(p,p.gpr[5],8);
        if(both && p.gpr[6]) data.emplace(p,p.gpr[6],8);
        if(offset) put_u64(p,*offset,extent.offset);
        if(data) put_u64(p,*data,extent.bytes);
        return 0;
    } catch(const std::out_of_range&) {return bad_argument;}
}
}
HostCall pamf_function(uint32_t nid) {
    switch(nid) {
    case 0xca8181c1: return [](Ppu& p){p.gpr[3]=sizes(p,false);};
    case 0x44f5c9e3: return [](Ppu& p){p.gpr[3]=sizes(p,true);};
    default: return nullptr;
    }
}
}
