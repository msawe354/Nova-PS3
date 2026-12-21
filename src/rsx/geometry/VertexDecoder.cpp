#include "rsx/RSXContext.hpp"
#include "cpu/ppu/PPU.hpp"
#include <bit>
#include <stdexcept>

namespace nova::rsx {
void decode_inline(Context& ctx) {
    // Inline records omit the address and stride of memory-backed arrays.
    // Consume all supplied attributes in slot order, including unused inputs.
    unsigned words=0;
    for(unsigned i=0;i<16;i++) {
        auto format=ctx.registers[0x1740/4+i];
        unsigned size=(format>>4)&15,type=format&15;
        if(!size) continue;
        if(type==2 && size<=4) words+=size;
        else if(type==4 && size==4) words++;
        else throw std::runtime_error("unsupported GCM inline attribute format");
    }
    if(!words || ctx.inline_words.empty() || ctx.inline_words.size()%words ||
       ctx.inline_words.size()/words>65536)
        throw std::runtime_error("invalid GCM inline vertex stream");
    ctx.inline_vertices.resize(ctx.inline_words.size()/words);
    size_t pos=0;
    for(auto& vertex:ctx.inline_vertices) {
        for(unsigned i=0;i<16;i++) {
            auto format=ctx.registers[0x1740/4+i];
            unsigned size=(format>>4)&15;
            auto& a=vertex[i];
            a={0,0,0,1};
            if(!size) continue;
            if((format&15)==2) {
                for(unsigned j=0;j<size;j++) a[j]=std::bit_cast<float>(ctx.inline_words[pos++]);
            } else {
                auto packed=ctx.inline_words[pos++];
                for(unsigned j=0;j<4;j++) a[j]=float((packed>>(24-j*8))&255)/255;
            }
        }
    }
}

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
