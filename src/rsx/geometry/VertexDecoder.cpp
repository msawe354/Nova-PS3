#include "rsx/RSXContext.hpp"
#include "cpu/ppu/PPU.hpp"
#include <algorithm>
#include <bit>
#include <stdexcept>

namespace nova::rsx {
namespace {
// Binary16 expands exactly into binary32. Keep signed zero, infinities and
// the significand payload (including NaNs); do not depend on host half support.
float half_to_float(uint16_t word) {
    const uint32_t sign=uint32_t(word&0x8000)<<16,exp=(word>>10)&31,f=word&1023;
    uint32_t bits=sign;
    if(exp==31) bits|=0x7f800000u|(f<<13);
    else if(exp) bits|=((exp+112)<<23)|(f<<13);
    else if(f) {
        const unsigned leading=std::bit_width(f)-1;
        bits|=((leading+103)<<23)|((f^(1u<<leading))<<(23-leading));
    }
    return std::bit_cast<float>(bits);
}
}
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

// Resolve array/element packets into an ordered stream. Do not consume only
// part of a packet when an index fetch fails on a later, unmapped page.
void append_vertex_batch(Ppu& p,Context& ctx,uint32_t method,uint32_t arg) {
    if(!ctx.inline_words.empty()) throw std::runtime_error("unsupported GCM mixed vertex data");
    const bool batch=method==0x1814 || method==0x1824;
    const unsigned n=batch?(arg>>24)+1:(method==0x180c?2:1);
    if(ctx.vertex_indices.size()>65536-n) throw std::runtime_error("invalid GCM vertex count");
    std::array<uint32_t,256> indices;
    const auto first=arg&0xffffff;
    if(method==0x1814) {
        for(unsigned i=0;i<n;++i) indices[i]=first+i;
    } else if(method==0x1824) {
        const auto offset=ctx.registers[0x181c/4],dma=ctx.registers[0x1820/4];
        if(dma&~0x11u) throw std::runtime_error("unsupported GCM index format");
        const unsigned bytes=(dma&16)?2:4;
        const bool main=dma&1;
        uint64_t pos=offset+uint64_t(first)*bytes;
        if((offset&(bytes-1)) || pos+n*bytes>(main?IoMap::limit:Context::bytes))
            throw std::runtime_error("invalid GCM index bounds");
        for(unsigned i=0;i<n;++i,pos+=bytes) {
            // Aligned 2/4-byte elements cannot cross an IO or VM page.
            auto ea=main?p.sysutil.gcm.translate(pos,true):std::optional<uint32_t>(Context::local+pos);
            if(!ea) throw std::runtime_error("unmapped GCM index array");
            const auto* v=p.memory.data()+p.translate(*ea,bytes,MemoryManager::Read);
            uint32_t value=0;
            for(unsigned j=0;j<bytes;++j) value=(value<<8)|v[j];
            indices[i]=value;
        }
    } else if(method==0x180c) {
        indices[0]=arg&65535;indices[1]=arg>>16;
    } else if(method==0x1810) indices[0]=arg;
    else throw std::runtime_error("invalid GCM vertex packet");
    const unsigned sentinel=ctx.registers[0x1db0/4];
    const bool restart=method!=0x1814 && ctx.registers[0x1dac/4];
    const auto matches=restart?std::count(indices.begin(),indices.begin()+n,sentinel):0;
    if(matches) {
        const auto mode=ctx.registers[0x1808/4];
        if(mode<5 || mode>9) throw std::runtime_error("unsupported GCM primitive restart");
        auto& pos=ctx.restart_positions;
        const auto needed=pos.size()+matches;
        if(needed>pos.capacity()) pos.reserve(std::max(needed,pos.capacity()*2));
    }
    const auto base=static_cast<unsigned>(ctx.vertex_indices.size());
    ctx.vertex_indices.insert(ctx.vertex_indices.end(),indices.begin(),indices.begin()+n);
    if(matches) for(unsigned i=0;i<n;++i)
        if(indices[i]==sentinel) ctx.restart_positions.push_back(base+i);
}

std::array<float,4> vertex_attribute(Ppu& p,const Context& ctx,unsigned slot,uint32_t index) {
    if(slot>=16) throw std::runtime_error("invalid GCM attribute index");
    const auto format=ctx.registers[0x1740/4+slot],address=ctx.registers[0x1680/4+slot];
    const unsigned count=(format>>4)&15,type=format&15,stride=(format>>8)&255;
    if(count<1 || count>4 || (format>>16)>1 || (address&0x70000000u))
        throw std::runtime_error("unsupported GCM vertex format");
    unsigned width;
    switch(type) {
    case 2:width=4;break; // F32
    case 3:case 5:width=2;break; // F16 / raw signed short
    case 4:width=1;break; // normalized unsigned bytes
    case 7:
        if(count!=4) throw std::runtime_error("unsupported GCM vertex format");
        width=1;break; // four raw unsigned byte components (UB256)
    default:throw std::runtime_error("unsupported GCM vertex format");
    }
    const bool main=address>>31;
    const auto offset=(address&0xfffffff)+uint64_t(index)*stride;
    if(offset+count*width>(main?IoMap::limit:Context::bytes))
        throw std::runtime_error("GCM vertex read outside memory");
    // Most attributes require a single translation. Split at a guest page
    // boundary: adjacent IO/VM pages need not be adjacent host addresses.
    std::array<uint8_t,16> data;
    for(unsigned copied=0;copied<count*width;) {
        const auto pos=uint32_t(offset)+copied;
        const auto n=std::min(count*width-copied,4096u-(pos&4095));
        const auto ea=main?p.sysutil.gcm.translate(pos,true):std::optional<uint32_t>(Context::local+pos);
        if(!ea) throw std::runtime_error("unmapped GCM vertex byte");
        std::memcpy(data.data()+copied,p.memory.data()+p.translate(*ea,n,MemoryManager::Read),n);
        copied+=n;
    }
    std::array<float,4> value{0,0,0,1};
    for(unsigned i=0;i<count;i++) {
        if(type==4) value[i]=data[i]/255.f;
        else if(type==7) value[i]=float(data[i]);
        else if(width==2) {
            const auto raw=uint16_t((uint16_t(data[2*i])<<8)|data[2*i+1]);
            value[i]=type==3?half_to_float(raw):float(std::bit_cast<int16_t>(raw));
        }
        else {
            uint32_t bits;
            std::memcpy(&bits,data.data()+4*i,4);
            if constexpr(std::endian::native==std::endian::little) bits=std::byteswap(bits);
            value[i]=std::bit_cast<float>(bits);
        }
    }
    return value;
}
}
