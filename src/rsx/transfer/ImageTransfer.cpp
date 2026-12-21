#include "rsx/RSXContext.hpp"
#include "cpu/ppu/PPU.hpp"
#include <sstream>

namespace nova::rsx {
void image_transfer(Ppu& p,Context& ctx,uint32_t method,uint32_t value) {
    auto& t=ctx.transfer;
    switch(method) {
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
