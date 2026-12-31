#include "hle/HLEModule.hpp"
#include "rsx/RSXContext.hpp"

namespace nova {
namespace {
constexpr uint32_t failure=0x802100ff;
using Context=rsx::Context;
// Experimental pitch classes, in bytes. Only full 256-byte units are used.
uint32_t tiled_pitch(uint64_t requested) {
    if(!requested || requested>65536) return 0;
    if(requested<=512) return 512;
    if(requested<=768) return 768;
    for(unsigned scale=128;scale<=8192;scale*=2) {
        for(unsigned factor:{8,10,12,13,14,16}) {
            auto bytes=scale*factor;
            if(bytes%256==0 && bytes>=requested) return bytes;
        }
    }
    return 0;
}
bool access(Ppu& p,uint64_t ptr,uint64_t size,MemoryManager::Access mode) {
    // The guest can pass low RAM, high static ELF data or a mapper object.
    // Validate without breaking PPU reservation tickets on failed preflight.
    try {p.backing(ptr,size,mode);return true;}
    catch(const std::out_of_range&) {return false;}
}
// An IO range can span separately allocated guest objects. The IO map stores
// effective addresses, so contiguous physical backing is not required.
bool io_range(Ppu& p,uint64_t addr,uint64_t bytes,MemoryManager::Access mode) {
    if(!bytes || bytes>rsx::IoMap::limit || addr>=Context::local ||
       bytes>Context::local-addr || ((addr|bytes)&(rsx::IoMap::page-1))) return false;
    for(uint64_t i=0;i<bytes;i+=65536)
        if(!access(p,addr+i,65536,mode)) return false;
    return true;
}
void update_tables(Ppu& p) {
    auto& map=p.sysutil.gcm;
    if(!map.context) return;
    auto& ctx=*map.context;
    auto half=[&](uint32_t ptr,uint32_t value) {
        p.memory[ptr]=value>>8;
        p.memory[ptr+1]=value;
    };
    p.translate(ctx.to_io(),8192+512,MemoryManager::Write);
    std::fill_n(p.memory.data()+ctx.to_io(),8192+512,0xff);
    for(auto region:map.regions) {
        for(uint32_t i=0;i<(region.size>>20);++i) {
            auto ea=(region.ea>>20)+i,io=(region.io>>20)+i;
            half(ctx.to_io()+2*ea,io);
            half(ctx.to_ea()+2*io,ea);
        }
    }
}
uint32_t initialize(Ppu& p) {
    auto& map=p.sysutil.gcm;
    auto out=p.gpr[3],command=p.gpr[4],bytes=p.gpr[5],io=p.gpr[6];
    if(!map.loaded || map.context || !out || !io || command<4096 || command>bytes ||
       command%4 || io>=Context::local || bytes>Context::local-io ||
       !access(p,out,4,MemoryManager::Write) || !io_range(p,io,bytes,MemoryManager::Write) ||
       p.vm.objects.contains(0) || p.vm.mappings.contains(Context::local) ||
       p.memory.size()>UINT32_MAX-Context::bytes) return failure;
    auto next=map;
    if(!next.insert(io,bytes,0)) return failure;
    auto ctx=std::make_shared<Context>();
    ctx->registers[0x324/4]=0x01010101;
    ctx->registers[0x8c0/4]=ctx->registers[0x8c4/4]=0xffff0000;
    auto base=p.pages.allocate(65536,65536);
    if(!base) return failure;
    ctx->base=base; ctx->io=io; ctx->size=bytes; ctx->backing=p.memory.size();
    try { p.memory.resize(p.memory.size()+Context::bytes); }
    catch(...) {p.pages.release(base);throw;}
    // Object zero is private to the graphics device. Mapper handles start above zero.
    p.vm.objects.emplace(0,VirtualAddressSpace::Object{ctx->backing,Context::bytes,rsx::IoMap::page,Context::local});
    p.vm.mappings.emplace(Context::local,0);
    std::fill_n(p.memory.data()+base,65536,0);
    p.store(base,io); p.store(base+4,io+command-4); p.store(base+8,io);
    p.store(ctx->control()+8,UINT32_MAX);
    next.context=ctx;
    map=std::move(next);
    update_tables(p);
    p.store(out,base);
    return 0;
}
template<uint32_t Id> void device(Ppu& p) {
    auto& r=p.gpr;
    auto ctx=p.sysutil.gcm.context;
    if(!ctx) throw std::runtime_error("GCM device not initialized");
    auto out=r[3];
    if constexpr(Id==0x4ae8d215) {
        if(out<1 || out>3) {r[3]=failure;return;}
        ctx->flip_mode=out;
    } else if constexpr(Id==0xacee8542) {
        if(out>=ctx->buffers.size() || !ctx->buffers[out].width || ctx->pending!=UINT32_MAX) {
            r[3]=failure;return;
        }
        ctx->pending=out;
        ctx->queue_event=true;
    } else if constexpr(Id==0xa41ef7e8 || Id==0xa91b0402 || Id==0x0a862772 || Id==0x06edea9e) {
        if(out) {
            if((out&3) || !access(p,out,8,MemoryManager::Read)) {r[3]=failure;return;}
            p.fetch(p.load(out));
        }
        if constexpr(Id==0xa41ef7e8) ctx->flip_handler=out;
        if constexpr(Id==0xa91b0402) ctx->vblank_handler=out;
        if constexpr(Id==0x0a862772) ctx->queue_handler=out;
        if constexpr(Id==0x06edea9e) ctx->user_handler=out;
    } else if constexpr(Id==0xe315a0b2) {
        if(!out || !access(p,out,24,MemoryManager::Write)) {r[3]=failure;return;}
        p.store(out,Context::local);p.store(out+4,ctx->io);
        p.store(out+8,Context::bytes);p.store(out+12,ctx->size);
        p.store(out+16,650000000);p.store(out+20,500000000);
    } else if constexpr(Id==0x2922aed0) {
        if(!out || !access(p,out,8,MemoryManager::Write)) {r[3]=failure;return;}
        p.store(out,ctx->to_io());p.store(out+4,ctx->to_ea());
    } else if constexpr(Id==0xa547adde) {r[3]=ctx->control();return;}
    else if constexpr(Id==0xf80196c1) {r[3]=out<256?ctx->labels()+out*16:0;return;}
    else if constexpr(Id==0xa53d12ae) {
        auto offset=r[4],pitch=r[5],width=r[6],height=r[7];
        if(out>=ctx->buffers.size() || !width || !height || width>4096 || height>4096 ||
           offset>=Context::bytes || pitch<width*4 || pitch>(Context::bytes-offset)/height) {
            r[3]=failure;return;
        }
        if(auto tile=ctx->tile_at(0,offset);tile && (tile->pitch!=pitch ||
           offset+pitch*height>uint64_t(tile->offset)+tile->size)) {r[3]=failure;return;}
        ctx->buffers[out]={uint32_t(offset),uint32_t(pitch),uint32_t(width),uint32_t(height)};
        for(unsigned i=0;i<4;i++) p.store(ctx->base+0x5000+16*out+4*i,r[4+i]);
    } else if constexpr(Id==0x0e6b0dae) {
        r[3]=ctx->base+0x5000;return;
    } else if constexpr(Id==0xd0b1d189 || Id==0xbd100dbc) {
        auto location=r[4],offset=r[5],size=r[6],pitch=r[7],compression=r[8],tag=r[9],bank=r[10];
        uint64_t limit=location?rsx::IoMap::limit:Context::bytes;
        if(out>=ctx->tiles.size() || location>1 || !size || ((offset|size)&65535) ||
           offset>=limit || size>limit-offset || !pitch || tiled_pitch(pitch)!=pitch ||
           compression>15 || tag>2047 || bank>3) {r[3]=failure;return;}
        ctx->tiles[out]=Context::Tile{uint32_t(location),uint32_t(offset),uint32_t(size),
            uint32_t(pitch),uint32_t(compression),uint32_t(tag),uint32_t(bank),Id==0xd0b1d189};
    } else if constexpr(Id==0xbd6d60d9 || Id==0xd9b7653e || Id==0x4524cccd) {
        if(out>=ctx->tiles.size()) {r[3]=failure;return;}
        auto& tile=ctx->tiles[out];
        if constexpr(Id==0xbd6d60d9) tile.reset();
        else if(tile) tile->bound=Id==0x4524cccd;
        else {r[3]=failure;return;}
    } else if constexpr(Id==0xd34a420d) {
        auto offset=r[4],width=r[5],height=r[6],start=r[7];
        if(out>=ctx->zcull.size() || offset>=Context::bytes || (offset&4095) ||
           !width || !height || width>4096 || height>4096 || (width|height)%64 ||
           width*height*2>Context::bytes-offset || start>UINT32_MAX || !r[1]) {r[3]=failure;return;}
        // The last four parameters occupy low halves of 8-byte stack slots.
        auto param=[&](unsigned i){return p.load(r[1]+48+i*8+4);};
        ctx->zcull[out]=Context::Zcull{uint32_t(offset),uint32_t(width),uint32_t(height),
            uint32_t(start),uint32_t(r[8]),uint32_t(r[9]),uint32_t(r[10]),
            param(8),param(9),param(10),param(11)};
    } else if constexpr(Id==0xa75640e8) {
        if(out>=ctx->zcull.size()) {r[3]=failure;return;}
        ctx->zcull[out].reset();
    }
    r[3]=0;
}
template<bool Fixed> void map_memory(Ppu& p) {
    auto& r=p.gpr;
    auto& map=p.sysutil.gcm;
    auto size=r[Fixed?5:4];
    if(!map.loaded || !io_range(p,r[3],size,MemoryManager::Read) ||
       (!Fixed && (!r[5] || !access(p,r[5],4,MemoryManager::Write)))) {
        r[3]=failure;
        return;
    }
    auto io=map.insert(r[3],size,Fixed?std::optional<uint64_t>(r[4]):std::nullopt);
    if(io && !Fixed) p.store(r[5],*io);
    if(io) update_tables(p);
    r[3]=io?0:failure;
}
template<bool Reverse> void convert(Ppu& p) {
    auto value=p.sysutil.gcm.translate(p.gpr[3],Reverse);
    if(!Reverse && p.sysutil.gcm.context && p.gpr[3]-Context::local<Context::bytes)
        value=uint32_t(p.gpr[3]-Context::local);
    auto out=p.gpr[4];
    if(!value || !out || !access(p,out,4,MemoryManager::Write)) {
        p.gpr[3]=failure;
        return;
    }
    p.store(out,*value);
    p.gpr[3]=0;
}
template<bool ByIO> void unmap(Ppu& p) {
    auto& map=p.sysutil.gcm;
    if(!map.erase(p.gpr[3],ByIO)) {
        p.gpr[3]=failure;return;
    }
    update_tables(p);
    p.gpr[3]=0;
}
}
void release_gcm(Ppu& p) {
    if(auto ctx=p.sysutil.gcm.context) {
        p.vm.mappings.erase(Context::local);
        p.vm.objects.erase(0);
        p.reservations.invalidate(ctx->backing,Context::bytes);
        p.memory.resize(ctx->backing);
        p.pages.release(ctx->base);
    }
    p.sysutil.gcm={};
}
HostCall gcm_function(uint32_t nid) {
    switch(nid) {
    case 0x055bd74d:return [](Ppu& p){p.gpr[3]=tiled_pitch(p.gpr[3]);};
    case 0x15bae46b:return [](Ppu& p){p.gpr[3]=initialize(p);};
    case 0xe315a0b2:return device<0xe315a0b2>;
    case 0x2922aed0:return device<0x2922aed0>;
    case 0xa547adde:return device<0xa547adde>;
    case 0xf80196c1:return device<0xf80196c1>;
    case 0xa53d12ae:return device<0xa53d12ae>;
    case 0x0e6b0dae:return device<0x0e6b0dae>;
    case 0xd0b1d189:return device<0xd0b1d189>;
    case 0xbd100dbc:return device<0xbd100dbc>;
    case 0xbd6d60d9:return device<0xbd6d60d9>;
    case 0x4524cccd:return device<0x4524cccd>;
    case 0xd9b7653e:return device<0xd9b7653e>;
    case 0xd34a420d:return device<0xd34a420d>;
    case 0xa75640e8:return device<0xa75640e8>;
    case 0x4ae8d215:return device<0x4ae8d215>;
    case 0xacee8542:return device<0xacee8542>;
    case 0xb2e761d4:return [](Ppu& p){
        if(!p.sysutil.gcm.context) throw std::runtime_error("GCM device not initialized");
        p.sysutil.gcm.context->flip_waiting=true;
    };
    case 0x72a577ce:return [](Ppu& p){
        if(!p.sysutil.gcm.context) throw std::runtime_error("GCM device not initialized");
        p.gpr[3]=p.sysutil.gcm.context->flip_waiting;
    };
    case 0x983fb9aa:return rsx::enqueue_wait_flip;
    case 0xdc09357e:
    case 0x21397818:return [](Ppu& p){p.gpr[3]=rsx::enqueue_flip(p);};
    case 0xa41ef7e8:return device<0xa41ef7e8>;
    case 0xa91b0402:return device<0xa91b0402>;
    case 0x0a862772:return device<0x0a862772>;
    case 0x06edea9e:return device<0x06edea9e>;
    case 0xa114ec67: return map_memory<false>;
    case 0x63441cb4: return map_memory<true>;
    case 0x626e8518: return [](Ppu& p) {
        // All current IO access runs in guest instruction order, including
        // the strict-ordering variant. No deferred writes are outstanding.
        if(p.gpr[6]!=0 && p.gpr[6]!=2) {p.gpr[3]=failure;return;}
        map_memory<true>(p);
    };
    case 0x21ac3697: return convert<false>;
    case 0x2a6fba9c: return convert<true>;
    case 0xdb23e867: return unmap<true>;
    case 0xefd00f54: return unmap<false>;
    default: return nullptr;
    }
}
}
