#include "rsx/RSXContext.hpp"
#include "cpu/ppu/PPU.hpp"
#include <bit>
#include <stdexcept>

namespace nova::rsx {
std::array<float,4> vertex_attribute(Ppu& p,const Context& ctx,unsigned slot,uint32_t index) {
    if(slot>=16) throw std::runtime_error("invalid GCM attribute index");
    const auto format=ctx.registers[0x1740/4+slot],address=ctx.registers[0x1680/4+slot];
    const unsigned count=(format>>4)&15,type=format&15,stride=(format>>8)&255;
    if(count<1 || count>4 || (type!=2 && type!=4) || (format>>16)>1 ||
       (address&0x70000000u)) throw std::runtime_error("unsupported GCM vertex format");
    const bool main=address>>31;
    const auto offset=(address&0xfffffff)+uint64_t(index)*stride;
    const auto width=type==2?4u:1u;
    if(offset+count*width>(main?IoMap::limit:Context::bytes))
        throw std::runtime_error("GCM vertex read outside memory");
    // Translate each byte independently. IO pages need not be adjacent in
    // PPU space and even a single float can straddle two mapped regions.
    auto byte=[&](uint32_t pos) {
        uint32_t ea=Context::local+pos;
        if(main) {
            auto mapped=p.sysutil.gcm.translate(pos,true);
            if(!mapped) throw std::runtime_error("unmapped GCM vertex byte");
            ea=*mapped;
        }
        return p.memory[p.translate(ea,1,MemoryManager::Read)];
    };
    std::array<float,4> value{0,0,0,1};
    for(unsigned i=0;i<count;i++) {
        if(type==4) value[i]=byte(offset+i)/255.f;
        else {
            uint32_t bits=0;
            for(unsigned j=0;j<4;j++) bits=(bits<<8)|byte(offset+i*4+j);
            value[i]=std::bit_cast<float>(bits);
        }
    }
    return value;
}
}
