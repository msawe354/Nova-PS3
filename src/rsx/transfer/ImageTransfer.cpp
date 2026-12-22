#include "rsx/RSXContext.hpp"
#include "cpu/ppu/PPU.hpp"
#include <sstream>
#include <cstring>

namespace nova::rsx {
namespace {
void blit(Ppu& p,const Context& ctx,uint32_t input_point) {
    const auto& s=ctx.scaled;
    const auto& d=ctx.transfer;
    // Straight local ARGB8 copies only. Other formats, DMA targets, clipping
    // and interpolation are not equivalent to copying these bytes.
    if(s.dma!=0xfeed0000 || d.dma!=0xfeed0000 || s.surface!=0x313371c3 ||
       s.conversion!=1 || s.format!=4 || d.format!=10 || s.operation!=3 ||
       s.clip_point!=s.out_point || s.clip_size!=s.out_size ||
       s.step_x!=(1u<<20) || s.step_y!=(1u<<20) || input_point ||
       (s.input_format>>16)!=2)
        throw std::runtime_error("unsupported GCM scaled image mode");
    const uint32_t w=s.out_size&65535,h=s.out_size>>16,x=s.out_point&65535,y=s.out_point>>16;
    const uint32_t src_pitch=s.input_format&65535, row=w*4;
    // The advertised input can be rounded up to 16 pixels for small copies.
    // At unity scale only the visible texels are read; never include padding.
    if(!w || !h || x+w>1024 || y+h>1024 || (s.input_size&65535)<w ||
       (s.input_size>>16)<h || ((src_pitch|d.pitch|s.offset|d.offset)&3) ||
       row>src_pitch || (x+w)*4>d.pitch)
        throw std::runtime_error("invalid GCM scaled image rectangle");
    const uint64_t src=s.offset,dst=uint64_t(d.offset)+uint64_t(y)*d.pitch+4*x;
    const uint64_t sn=uint64_t(h-1)*src_pitch+row,dn=uint64_t(h-1)*d.pitch+row;
    if(src+sn>Context::bytes || dst+dn>Context::bytes)
        throw std::runtime_error("invalid GCM scaled image bounds");
    for(const auto& t:ctx.tiles)
        if(t && t->bound && t->location==0) {
            const uint64_t end=uint64_t(t->offset)+t->size;
            if((src<end && t->offset<src+sn) || (dst<end && t->offset<dst+dn))
                throw std::runtime_error("unsupported tiled GCM scaled image");
        }
    // Local RSX storage is one contiguous VM device allocation. Preflight
    // both complete spans without invalidating reservations or writing rows.
    const uint64_t from=p.vm.physical(Context::local+src,sn,false);
    const uint64_t to=p.vm.physical(Context::local+dst,dn,true);
    if(from+sn>p.memory.size() || to+dn>p.memory.size())
        throw std::runtime_error("invalid GCM scaled image backing");
    if(from<to+dn && to<from+sn)
        throw std::runtime_error("unsupported overlapping GCM scaled image spans");
    for(uint32_t i=0;i<h;i++) {
        const uint64_t dest_row=to+uint64_t(i)*d.pitch;
        p.reservations.invalidate(dest_row,row);
        std::memcpy(p.memory.data()+dest_row,p.memory.data()+from+uint64_t(i)*src_pitch,row);
    }
}
}
void image_transfer(Ppu& p,Context& ctx,uint32_t method,uint32_t value) {
    auto& t=ctx.transfer;
    auto& s=ctx.scaled;
    switch(method) {
    case 0xc184:s.dma=value;return;
    case 0xc198:s.surface=value;return;
    case 0xc2fc:s.conversion=value;return;
    case 0xc300:s.format=value;return;
    case 0xc304:s.operation=value;return;
    case 0xc308:s.clip_point=value;return;
    case 0xc30c:s.clip_size=value;return;
    case 0xc310:s.out_point=value;return;
    case 0xc314:s.out_size=value;return;
    case 0xc318:s.step_x=value;return;
    case 0xc31c:s.step_y=value;return;
    case 0xc400:s.input_size=value;return;
    case 0xc404:s.input_format=value;return;
    case 0xc408:s.offset=value;return;
    case 0xc40c:blit(p,ctx,value);return;
    case 0x6188:t.dma=value;return;
    case 0x6300:t.format=value;return;
    case 0x6304:t.pitch=value>>16;return;
    case 0x630c:t.offset=value;return;
    case 0xa2fc:t.operation=value;return;
    case 0xa300:t.source_format=value;return;
    case 0xa304:t.point=value;return;
    case 0xa308:t.output=value;return;
    case 0xa30c:t.input=value;t.cursor=0;return;
    }
    if(method<0xa400 || method>=0xc000 || (method&3)) {
        std::ostringstream msg;
        msg<<"unsupported GCM method 0x"<<std::hex<<method;
        throw std::runtime_error(msg.str());
    }
    if(t.operation!=3 || t.source_format!=4 || (t.format!=10 && t.format!=11))
        throw std::runtime_error("unsupported GCM inline image format");
    const unsigned width=t.input&65535,height=t.input>>16;
    const unsigned left=t.point&65535,top=t.point>>16;
    const unsigned out_width=t.output&65535,out_height=t.output>>16;
    if(!width || !height || !out_width || !out_height || width<out_width || height!=out_height ||
       t.cursor>=width*height || (t.offset&3) || (t.pitch&3) || (left+out_width)*4>t.pitch)
        throw std::runtime_error("invalid GCM inline rectangle");
    auto x=t.cursor%width,y=t.cursor/width;
    if(x<out_width) {
        const uint64_t pos=t.offset+uint64_t(top+y)*t.pitch+4*(left+x);
        if(t.dma==0xfeed0000 && pos+4<=Context::bytes) {
            p.store(Context::local+pos,value);
        } else if(t.dma==0xfeed0001 && pos+4<=IoMap::limit) {
            auto ea=p.sysutil.gcm.translate(pos,true);
            if(!ea) throw std::runtime_error("unmapped GCM inline destination");
            p.store(*ea,value);
        } else throw std::runtime_error("invalid GCM inline destination");
    }
    ++t.cursor;
}
}
