#include "rsx/RSXContext.hpp"
#include <span>
#include "gpu/vulkan/VulkanRenderer.hpp"
#include "cpu/ppu/PPU.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <chrono>
namespace nova::rsx {
namespace {
// One argument, driver flip on the primary head.
constexpr uint32_t flip_packet=0x0004e920,failure=0x802100ff;
uint32_t word(Ppu& p,uint32_t io) {
    auto ea=p.sysutil.gcm.translate(io,true);
    if(!ea) throw std::runtime_error("unmapped GCM FIFO address");
    return p.load(*ea);
}
void consume(Ppu& p,Context& ctx) {
    auto ctl=ctx.control();
    auto get=p.load(ctl+4),put=p.load(ctl);
    if(get==put || ctx.pending!=UINT32_MAX || ctx.user_event) return;
    if(((get|put)&3) || get>=IoMap::limit || put>IoMap::limit)
        throw std::runtime_error("invalid GCM FIFO pointers");
    for(unsigned i=0;i<256 && get!=put;++i) {
        auto header=word(p,get);
        if(header==flip_packet) {
            if(get>IoMap::limit-8 || get+4==put) throw std::runtime_error("incomplete GCM flip");
            auto id=word(p,get+4);
            if(id>=ctx.buffers.size() || !ctx.buffers[id].width)
                throw std::runtime_error("unregistered display buffer");
            ctx.pending=id;
            ctx.queue_event=true;
            get+=8;
            break;
        }
        if(header==0x0004eb00) {
            if(get>IoMap::limit-8 || get+4==put) throw std::runtime_error("incomplete GCM interrupt");
            ctx.user_event=word(p,get+4);
            get+=8;
            break;
        }
        if(!header) get+=4;
        else if(header==0x00020000) {
            if(!ctx.fifo_return) throw std::runtime_error("GCM FIFO return without call");
            get=*ctx.fifo_return;
            ctx.fifo_return.reset();
        }
        else if((header&3)==2) {
            if(ctx.fifo_return) throw std::runtime_error("unsupported GCM nested call");
            auto target=header&~3u;
            if(target>=IoMap::limit || target==get || !p.sysutil.gcm.translate(target,true))
                throw std::runtime_error("invalid GCM FIFO call target");
            ctx.fifo_return=get+4;
            get=target;
        }
        else if((header&3)==1) get=header&~3u;
        else if((header&0xe0000003)==0x20000000) get=header&0x1ffffffc;
        else {
            auto count=(header>>18)&2047,method=header&0xfffc;
            auto stride=header&0x40000000?0u:4u;
            auto end=get+4+4*count;
            if((header&~0x5ffcfffcU) || !count || end>IoMap::limit ||
               (put>get && end>put) || (method&0x1ffc)+stride*(count-1)>=8192)
                throw std::runtime_error("invalid GCM FIFO packet method="+std::to_string(method)+
                    " count="+std::to_string(count)+" channel="+std::to_string((header>>13)&7)+
                    " flags="+std::to_string(header&~0x5ffcfffcU));
            if(std::getenv("NOVA_TRACE_FIFO"))
                std::fprintf(stderr,"IO %08x method=%04x count=%u\n",get,method,count);
            const bool paired_acquire=method==0x64 && count==2 && stride==4;
            if(method==0x68 || paired_acquire) {
                if(paired_acquire) surface_method(p,ctx,0x64,word(p,get+4));
                auto offset=ctx.registers[0x64/4];
                if((!paired_acquire && count!=1) || offset>=4096 || (offset&3))
                    throw std::runtime_error("invalid GCM semaphore acquire");
                if(p.load(ctx.labels()+offset)!=word(p,paired_acquire?get+8:get+4)) return;
                get=end;
                p.store(ctl+4,get);
                continue;
            }
            for(unsigned n=0;n<count;++n) {
                const auto index=method+n*stride,value=word(p,get+4+n*4);
                if(index<0x2000) surface_method(p,ctx,index,value);
                else image_transfer(p,ctx,index,value);
            }
            get=end;
        }
        p.store(ctl+4,get);
        if(get>=IoMap::limit && get!=put) throw std::runtime_error("GCM FIFO outside IO");
    }
    p.store(ctl+4,get);
}
void scan(Ppu& p,Context& ctx) {
    auto b=ctx.buffers.at(ctx.pending);
    auto row=b.width*4;
    ctx.scanout.resize(size_t(row)*b.height);
    for(unsigned y=0;y<b.height;y++) {
        auto src=p.translate(uint64_t(Context::local)+b.offset+y*b.pitch,row,MemoryManager::Read);
        std::memcpy(ctx.scanout.data()+size_t(y)*row,p.memory.data()+src,row);
    }
}
// Optional local capture of a completed guest flip. Never sample a draw in
// progress, and ignore variation confined to the non-displayed alpha byte.
void capture(const Context& ctx) {
    static thread_local int best=0;
    static thread_local unsigned frames=0;
    // A software framebuffer can change on each blit without a 3D draw.
    const bool series=std::getenv("NOVA_CAPTURE_SERIES")!=nullptr;
    static thread_local unsigned blits=0;
    bool sample=false;
    if(series) {
        if(!ctx.has_draw) sample=++blits<=12;
        else {
            ++frames;
            sample=(frames<=128 && !(frames&(frames-1))) || (frames%400==0 && frames<=4800);
        }
    }
    if(best>=128 && !sample) return;
    auto b=ctx.buffers.at(ctx.pending);
    auto& pixels=ctx.scanout;
    int range=0;
    for(size_t i=4;i<pixels.size();i+=4) {
        for(unsigned c=1;c<=3;c++) range=std::max(range,std::abs(int(pixels[i+c])-pixels[c]));
        if(range>=128) break;
    }
    if(!sample && (range<=best || (best && range<2*best))) return;
    auto name="nova-scanout-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".bmp";
    std::ofstream out(name,std::ios::binary|std::ios::noreplace);
    if(!out) return;
    auto le=[&](uint32_t v){for(int i=0;i<4;i++) out.put(char(v>>(8*i)));};
    out.write("BM",2);le(54+pixels.size());le(0);le(54);le(40);le(b.width);le(0u-b.height);
    le(0x200001);le(0);le(pixels.size());le(0);le(0);le(0);le(0);
    std::vector<uint8_t> bgra(pixels.size());
    for(size_t i=0;i<pixels.size();i+=4) {
        bgra[i]=pixels[i+3];bgra[i+1]=pixels[i+2];bgra[i+2]=pixels[i+1];bgra[i+3]=255;
    }
    out.write(reinterpret_cast<const char*>(bgra.data()),bgra.size());
    if(out.flush()) best=std::max(best,range);
}
}
namespace {
bool append(Ppu& p,uint64_t descriptor,std::span<const uint32_t> packet) {
    if(!descriptor || descriptor>UINT32_MAX-16 || (descriptor&3)) return false;
    // Validate the complete update without modifying guest reservations on failure.
    // The FIFO and context are ordinary guest memory, not SPU MMIO registers.
    const auto bytes=4*packet.size();
    uint32_t current{};
    try {
        p.backing(descriptor,12,MemoryManager::Read);
        auto begin=p.load(descriptor),end=p.load(descriptor+4);
        current=p.load(descriptor+8);
        if((current&3) || current<begin || uint64_t(current)+bytes>end) return false;
        p.backing(current,bytes,MemoryManager::Write);
        p.backing(descriptor+8,4,MemoryManager::Write);
    } catch(const std::out_of_range&) {return false;}
    for(size_t n=0;n<packet.size();n++) p.store(current+4*n,packet[n]);
    p.store(descriptor+8,current+uint32_t(bytes));
    return true;
}
}
uint32_t enqueue_flip(Ppu& p) {
    auto& ctx=p.sysutil.gcm.context;
    const auto id=p.gpr[4];
    if(!ctx || id>=ctx->buffers.size() || !ctx->buffers[id].width) return failure;
    const std::array<uint32_t,2> packet{flip_packet,uint32_t(id)};
    return append(p,p.gpr[3],packet)?0:failure;
}
void enqueue_wait_flip(Ppu& p) {
    // The GPU (not the calling PPU) waits on display semaphore 1.
    const std::array<uint32_t,3> packet{0x00080064,16,0};
    if(!p.sysutil.gcm.context || !append(p,p.gpr[3],packet))
        throw std::runtime_error("invalid GCM flip-wait context or unsupported FIFO refill");
}
// One virtual output. A guest flip can display an unchanged image.
void service_display(Ppu& p,uint64_t now) {
    auto& ctx=*p.sysutil.gcm.context;
    if(p.pc==callback_return) {
        if(!ctx.interrupted || ctx.interrupted->id!=p.id)
            throw std::runtime_error("unexpected display callback return");
        static_cast<ThreadState&>(p)=*ctx.interrupted;
        ctx.interrupted.reset();
        return;
    }
    if(ctx.interrupted || p.ended) return;
    consume(p,ctx);
    const auto interval=p.sysutil.display.resolution==5?20000u:16667u;
    if(!ctx.next_vblank) ctx.next_vblank=now+interval;
    bool vblank=now>=ctx.next_vblank;
    if(vblank) ctx.next_vblank+=((now-ctx.next_vblank)/interval+1)*interval;
    if(ctx.pending!=UINT32_MAX && (vblank || ctx.flip_mode!=2)) {
        scan(p,ctx);
        const auto& shown=ctx.buffers.at(ctx.pending);
        // A video decoder or PPU may fill a display buffer without an RSX draw.
        if(p.sysutil.present_frame)
            p.sysutil.present_frame(ctx.scanout,shown.width,shown.height);
#ifdef _WIN32
        else if(std::getenv("NOVA_WINDOW"))
            present_vulkan(ctx.scanout,shown.width,shown.height);
#endif
        if(std::getenv("NOVA_CAPTURE_FRAME")) capture(ctx);
        if(std::getenv("NOVA_TRACE_FIFO")) {
            bool uniform=true;
            for(size_t i=4;i<ctx.scanout.size();i+=4) {
                if(std::memcmp(ctx.scanout.data(),ctx.scanout.data()+i,4)) {uniform=false;break;}
            }
            std::fprintf(stderr,"scanout buffer=%u bytes=%zu uniform=%d\n",ctx.pending,ctx.scanout.size(),int(uniform));
        }
        if(std::getenv("NOVA_FRAME_STATS")) {
            using namespace std::chrono;
            const auto us=duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
            std::fprintf(stderr,"NOVA_FRAME_TICK %lld %d\n",static_cast<long long>(us),int(ctx.draw_since_flip));
        }
        // Publishing or queuing a flip is not completion. Only a real
        // display update releases the reserved semaphore and CPU status.
        for(unsigned n=0;n<16;n+=4) p.store(ctx.labels()+16+n,0);
        ctx.flip_waiting=false;
        ctx.draw_since_flip=false;
        ctx.front=ctx.pending;
        ctx.pending=UINT32_MAX;
        ctx.flip_event=true;
    }
    uint32_t desc=vblank?ctx.vblank_handler:0,arg=0;
    if(!desc && ctx.user_event) {
        desc=ctx.user_handler;
        arg=*ctx.user_event;
        ctx.user_event.reset();
    }
    if(!desc && ctx.queue_event) {
        ctx.queue_event=false;
        desc=ctx.queue_handler;
    }
    if(!desc && ctx.flip_event) {
        ctx.flip_event=false;
        desc=ctx.flip_handler;
    }
    if(!desc) return;
    auto entry=p.load(desc);
    p.fetch(entry);
    if(p.gpr[1]<512) throw std::runtime_error("display callback without stack");
    auto frame=(p.gpr[1]-512)&~15ull;
    auto address=p.translate(frame,128,MemoryManager::Write);
    std::fill_n(p.memory.data()+address,128,0);
    p.store(frame+4,p.gpr[1]);
    ctx.interrupted=static_cast<ThreadState&>(p);
    p.gpr[1]=frame; p.gpr[2]=p.load(desc+4); p.gpr[3]=arg;
    p.lr=callback_return; p.pc=entry;
}
}
