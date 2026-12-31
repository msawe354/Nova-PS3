#include "diagnostics/Missing.hpp"
#include "rsx/RSXContext.hpp"
#include "rsx/commands/MappedColorTarget.hpp"
#include "rsx/shaders/ShaderProgram.hpp"
#include "rsx/fifo/FIFOParser.hpp"
#include <sstream>
namespace nova::rsx {
DepthSurface depth_surface(const Context& ctx,unsigned right,unsigned bottom) {
    const auto format=ctx.registers[0x208/4],dma=ctx.registers[0x198/4];
    const auto offset=ctx.registers[0x214/4],pitch=ctx.registers[0x22c/4];
    if(!right || !bottom) throw std::runtime_error("invalid GCM depth target dimensions");
    const uint64_t end=offset+uint64_t(bottom-1)*pitch+uint64_t(right)*4;
    if((format&0xffe0)!=0x0140 || (dma && dma!=0xfeed0000))
        throw std::runtime_error("unsupported GCM depth format or location");
    if(((offset|pitch)&3) || pitch<right*4 || end>Context::bytes)
        throw std::runtime_error("invalid GCM depth target");
    for(const auto& tile:ctx.tiles)
        if(tile && tile->bound && !tile->location && tile->compression &&
           tile->offset<end && offset<uint64_t(tile->offset)+tile->size)
            throw std::runtime_error("unsupported GCM compressed depth target");
    return {offset,pitch};
}
namespace {
// Linear 32-bit color attachments. Reject unsupported targets before
// touching memory, including out-of-bounds rectangles.
void clear(Ppu& p,Context& ctx,uint32_t bits) {
    auto reg=[&](unsigned offset){return ctx.registers[offset/4];};
    if(!bits || (bits&~0xf3u)) throw std::runtime_error("unsupported RSX mask");
    auto mask=(bits&0xf0)?color_mask(bits&0xf0):0u,enable=reg(0x220),color=reg(0x1d90);
    auto channels=reg(0x324);
    mask&=((channels&1)?0xffu:0)|((channels&0x100)?0xff00u:0)|
          ((channels&0x10000)?0xff0000u:0)|((channels&0x1000000)?0xff000000u:0);
    const auto format=reg(0x208);
    if((format&0xff1f)==0x105) mask&=0x00ffffffu; // XRGB8 has no writable alpha
    if(!mask) enable=0;
    if(!(enable&15) && !(bits&3)) return;
    if((enable&15) && ((format&0xff00)!=0x100 || ((format&31)!=5 && (format&31)!=8)))
        throw std::runtime_error("unsupported GCM color format");
    unsigned x=reg(0x200)&65535,y=reg(0x204)&65535,w=reg(0x200)>>16,h=reg(0x204)>>16;
    auto clip=[](unsigned& pos,unsigned& size,uint32_t scissor) {
        unsigned begin=scissor&65535,end=begin+(scissor>>16);
        auto left=std::max(begin,pos),right=std::min(end,pos+size);
        pos=left;size=right>left?right-left:0;
    };
    clip(x,w,reg(0x8c0));clip(y,h,reg(0x8c4));
    if(w>4096 || h>4096) throw std::runtime_error("GCM clear dimensions");
    if(!w || !h) return;
    constexpr unsigned address[]={0x210,0x218,0x288,0x28c};
    constexpr unsigned stride[]={0x20c,0x21c,0x280,0x284};
    constexpr unsigned dma[]={0x194,0x18c,0x1b4,0x1b8};
    std::optional<MappedColorTarget> mapped;
    for(unsigned i=0;i<4;i++) if(enable&(1u<<i)) {
        auto offset=reg(address[i]),pitch=reg(stride[i]);
        if(reg(dma[i])==0xfeed0001) {
            if((enable&15)!=(1u<<i))
                throw std::runtime_error("unsupported mapped GCM clear with other attachments");
            mapped.emplace(p,ctx,offset,pitch,x,y,w,h);
            continue;
        }
        if((reg(dma[i]) && reg(dma[i])!=0xfeed0000) || ((offset|pitch)&3) ||
           pitch<(x+w)*4 || uint64_t(offset)+uint64_t(y+h-1)*pitch+4*(x+w)>Context::bytes)
            throw std::runtime_error("unsupported GCM clear target");
    }
    if(bits&3) {
        auto z=depth_surface(ctx,x+w,y+h);
        if(mapped) mapped->check_depth(p,z,x,y,w,h,true);
        uint32_t zmask=((bits&1)?0xffffff00u:0u)|((bits&2)?0xffu:0u),zval=reg(0x1d8c);
        if constexpr(std::endian::native==std::endian::little) {
            zmask=std::byteswap(zmask); zval=std::byteswap(zval);
        }
        for(unsigned row=y;row<y+h;row++) {
            auto addr=uint64_t(Context::local)+z.offset+row*z.pitch+x*4;
            auto* dst=p.memory.data()+p.translate(addr,4*w,MemoryManager::Write);
            for(unsigned i=0;i<w;++i,dst+=4) {
                uint32_t old;
                std::memcpy(&old,dst,4);
                auto next=(old&~zmask)|(zval&zmask);
                std::memcpy(dst,&next,4);
            }
        }
    }
    // Translate and invalidate reservations once per row. Keep the native
    // representation of both operands in guest byte order for masked clears.
    if constexpr(std::endian::native==std::endian::little) {
        color=std::byteswap(color);
        mask=std::byteswap(mask);
    }
    std::array<uint32_t,4096> solid;
    if(mask==UINT32_MAX) std::fill_n(solid.begin(),w,color);
    auto fill=[&](uint8_t* dst,unsigned /*packed*/,unsigned n) {
        if(mask==UINT32_MAX) std::memcpy(dst,solid.data(),n);
        else for(unsigned j=0;j<n;j+=4) {
            uint32_t value;
            std::memcpy(&value,dst+j,4);
            value=(value&~mask)|(color&mask);
            std::memcpy(dst+j,&value,4);
        }
    };
    if(mapped) {mapped->write(p,fill);return;}
    for(unsigned i=0;i<4;i++) if(enable&(1u<<i)) {
        for(unsigned row=y;row<y+h;row++) {
            auto addr=uint64_t(Context::local)+reg(address[i])+row*reg(stride[i])+x*4;
            fill(p.memory.data()+p.translate(addr,4*w,MemoryManager::Write),0,4*w);
        }
    }
}
}
void surface_method(Ppu& p,Context& ctx,uint32_t method,uint32_t value) {
    if(ctx.vertex.write(method,value)) return;
    // Raster state persists across submissions. Draws still require a
    // matching shader pipeline and must not be acknowledged by this path.
    if((method>=0x300 && method<=0x388) || (method>=0xa20 && method<=0xa3c) ||
       (method>=0xa60 && method<=0xa7c) || (method>=0x1680 && method<0x16c0) ||
       (method>=0x1740 && method<0x1780) || (method>=0xb00 && method<0xb60) ||
       (method>=0x1840 && method<0x1880) || (method>=0x1a00 && method<0x1c00)) {
        ctx.registers.at(method/4)=value;
        return;
    }
    switch(method) {
    case 0x1808: {
        auto& primitive=ctx.registers[method/4];
        if(value>10 || (value && primitive) || (!value && !primitive))
            throw std::runtime_error("invalid GCM begin/end sequence");
        if(value) {
            ctx.inline_words.clear();
            ctx.vertex_indices.clear();ctx.restart_positions.clear();
            ctx.inline_vertices.clear();
        } else if(!ctx.inline_words.empty() || !ctx.vertex_indices.empty()) {
            if(!ctx.inline_words.empty()) decode_inline(ctx);
            draw_vertices(p,ctx);
        }
        primitive=value;
        return;
    }
    case 0x180c:case 0x1810:case 0x1814:case 0x1818:case 0x1824:
        if(!ctx.registers[0x1808/4]) throw std::runtime_error("invalid GCM draw outside begin/end");
        if(method==0x1818) {
            if(!ctx.vertex_indices.empty()) throw std::runtime_error("unsupported GCM mixed vertex data");
            if(ctx.inline_words.size()>=262144) throw std::runtime_error("invalid GCM inline size");
            ctx.inline_words.push_back(value);
            return;
        }
        append_vertex_batch(p,ctx,method,value);
        return;
    case 0x1710:case 0x1714:case 0x1718:case 0x1fd8:
        // The synchronous renderer revalidates image inputs against guest
        // memory before drawing; these hints need not carry coherence.
        return;
    case 0x181c:case 0x1820:case 0x1828:case 0x182c:case 0x1830:
    case 0x1fc0:case 0x1ff8:
        ctx.registers[method/4]=value;return;
    case 0x60:case 0x64:
        if(method==0x64 && ((value&3) || value>=4096))
            throw std::runtime_error("invalid GCM semaphore offset");
        ctx.registers[method/4]=value;return;
    case 0x6c:p.store(ctx.labels()+ctx.registers[0x64/4],value);return;
    case 0x1d70:case 0x1d74: {
        auto offset=ctx.registers[0x1d6c/4];
        if((offset&15) || offset>=4096) throw std::runtime_error("bad GCM label offset");
        if(method==0x1d70) value=(value&0xff00ff00)|((value&0xff)<<16)|((value>>16)&0xff);
        p.store(ctx.labels()+offset,value);
        return;
    }
    case 0x50: p.store(ctx.control()+8,value);return;
    case 0x100:case 0x110:return; // NOP and wait-for-idle on a synchronous backend
    case 0x18c:case 0x194:case 0x198:case 0x1b4:case 0x1b8:
    case 0x394:case 0x398:case 0x1ef8:case 0x1ff0:case 0x1ff4:
    case 0x2b8:case 0x1834:case 0x183c:case 0x1fcc:case 0x1a8:case 0x1450:
    case 0x8c0:case 0x8c4:case 0x8cc:case 0x8e4:case 0xa00:case 0xa04:
    case 0x142c:case 0x1478:case 0x1d60:case 0x1d6c:case 0x1d78:case 0x1d7c:
    case 0x1d84:case 0x1d88:case 0x1d8c:case 0x1dac:case 0x1db0:
    case 0x200:case 0x204:case 0x208:case 0x20c:case 0x210:case 0x214:
    case 0x218:case 0x21c:case 0x220:case 0x22c:
    case 0x280:case 0x284:case 0x288:case 0x28c:case 0x1d90:
        ctx.registers[method/4]=value;return;
    case 0x1d94:clear(p,ctx,value);return;
    }
    std::ostringstream message;
    message<<"unsupported GCM method 0x"<<std::hex<<method;
    if(explore_missing() && method>=0x100 && !(method&3) && method/4<ctx.registers.size()) {
        ctx.registers[method/4]=value;
        missing_calls().record(message.str(),"value=%08x",unsigned(value));
        return;
    }
    throw std::runtime_error(message.str());
}
}
