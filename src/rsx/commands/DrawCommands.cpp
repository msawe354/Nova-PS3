#include "gpu/vulkan/VulkanRenderer.hpp"
#include "cpu/ppu/PPU.hpp"
#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace nova::rsx {
namespace {
// Both GCM surfaces and identity-remapped textures are byte ordered ARGB.
// Rotate whole pixels so the compiler can vectorize without aliasing loads.
template<bool ToRGBA,bool Opaque=false>
void reorder(uint8_t* dst,const uint8_t* src,unsigned bytes) {
    for(unsigned i=0;i<bytes;i+=4) {
        uint32_t pixel;
        std::memcpy(&pixel,src+i,4);
        constexpr bool little=std::endian::native==std::endian::little;
        if constexpr(Opaque) pixel|=little?0xffu:0xff000000u;
        pixel=std::rotr(pixel,ToRGBA==little?8:-8);
        std::memcpy(dst+i,&pixel,4);
    }
}
// Bpp is the guest-memory stride; the Vulkan upload is always RGBA8.
template<unsigned Bpp>
Texture load_linear(Ppu& p,Context& ctx) {
    auto r=[&](int m){return ctx.registers[m/4];};
    unsigned format=r(0x1a04),location=format&3,kind=(format>>8)&255;
    unsigned pitch=r(0x1840)&0xfffff,remap=r(0x1a10),address=r(0x1a00);
    Texture t;
    t.width=r(0x1a18)>>16;t.height=r(0x1a18)&65535;
    t.s=r(0x1a08)&15;t.t=(r(0x1a08)>>8)&15;
    t.min=(r(0x1a14)>>16)&7;t.mag=(r(0x1a14)>>24)&7;
    if(!(r(0x1a0c)>>31) || (location!=1 && location!=2) || ((format>>4)&15)!=2 ||
       (remap>>16) || (format&4) || (format>>16)!=1)
        throw std::runtime_error("unsupported GCM texture layout");
    if(!t.width || !t.height || t.width>4096 || t.height>4096 || pitch<t.width*Bpp ||
       ((pitch|address)&(Bpp-1)) || address+uint64_t(t.height-1)*pitch+t.width*Bpp>
            (location==1?Context::bytes:IoMap::limit))
        throw std::runtime_error("invalid GCM texture bounds");
    unsigned map[4];
    for(unsigned i=0;i<4;i++) {
        auto mode=(remap>>(8+i*2))&3;
        if(mode==3) throw std::runtime_error("invalid GCM texture remap");
        map[(i+3)&3]=mode==2?(remap>>(2*i))&3:4+mode;
    }
    const TextureRect full{0,0,t.width,t.height};
    auto visit=[&](TextureRect region,auto consume) {
        for(unsigned y=region.y;y<region.y+region.height;++y) {
            unsigned x=region.x;
            unsigned pos=address+y*pitch+Bpp*x;
            for(unsigned left=region.width*Bpp;left;) {
                // Translate current mappings at every use, including aliases
                // and rows crossing separately backed IO/page boundaries.
                unsigned bytes=std::min(left,4096-(pos&4095));
                auto ea=location==1?std::optional<uint32_t>(Context::local+pos):p.sysutil.gcm.translate(pos,true);
                if(!ea) throw std::runtime_error("unmapped GCM texture");
                auto src=p.memory.data()+p.translate(*ea,bytes,MemoryManager::Read);
                if(!consume(src,x,y,bytes)) return false;
                left-=bytes;pos+=bytes;x+=bytes/Bpp;
            }
        }
        return true;
    };
    const auto decode=[&](uint8_t* dst,const uint8_t* src,unsigned bytes) {
        if constexpr(Bpp==2) {
            const auto unorm=[](unsigned n,unsigned max)->uint8_t {return (n*255+max/2)/max;};
            for(unsigned i=0;i<bytes;i+=2) {
                const unsigned word=(unsigned(src[i])<<8)|src[i+1];
                uint8_t channels[6]={255,0,0,0,0,255}; // A, R, G, B, zero, one
                if(kind==0xa3) { // A4R4G4B4
                    for(unsigned c=0;c<4;++c) channels[c]=((word>>(12-4*c))&15)*17;
                } else {
                    const bool rgb565=kind==0xa4;
                    channels[0]=rgb565 || (word&0x8000)?255:0;
                    channels[1]=unorm((word>>(rgb565?11:10))&31,31);
                    channels[2]=unorm((word>>5)&(rgb565?63:31),rgb565?63:31);
                    channels[3]=unorm(word&31,31);
                }
                for(unsigned lane:map) *dst++=channels[lane];
            }
        } else if(remap==0xaae4) reorder<true>(dst,src,bytes);
        else if(remap==0xa9e4) reorder<true,true>(dst,src,bytes);
        else for(unsigned i=0;i<bytes;i+=4) {
            const uint8_t channels[]={src[i],src[i+1],src[i+2],src[i+3],0,255};
            for(unsigned lane:map) *dst++=channels[lane];
        }
    };
    const auto offset=[&](unsigned x,unsigned y) {return (y*t.width+x)*4;};
    const auto source_offset=[&](unsigned x,unsigned y) {return (y*t.width+x)*Bpp;};
    const auto bytes=full.bytes();
    auto& memo=ctx.texture_memo;
    constexpr unsigned max_memo_bytes=16u<<20;
    if(!ctx.texture_reuse || bytes>max_memo_bytes) {
        memo.reset();
        t.rgba.resize(bytes);
        visit(full,[&](const uint8_t* src,unsigned x,unsigned y,unsigned count) {
            decode(t.rgba.data()+offset(x,y),src,count);
            return true;
        });
        ++ctx.texture_work.decoded;
        return t;
    }

    // Current RSX calls are synchronous and the guest cannot run during this
    // draw. Compare actual source bytes, regardless of their producer.
    if(memo && memo->width==t.width && memo->height==t.height &&
       memo->format==format && memo->remap==remap) {
        unsigned left=t.width,top=t.height,right=0,bottom=0;
        const auto completed=visit(full,[&](const uint8_t* src,unsigned x,unsigned y,unsigned count) {
            const auto* old=memo->source.data()+source_offset(x,y);
            if(std::memcmp(old,src,count)==0) return true;
            if(!ctx.texture_partial) return false;
            unsigned first=0,last=count;
            // This chunk differs; at least one guest texel is different.
            while(first<last && std::memcmp(old+first,src+first,Bpp)==0) first+=Bpp;
            while(last>first && std::memcmp(old+last-Bpp,src+last-Bpp,Bpp)==0) last-=Bpp;
            if(first==last) return true;
            left=std::min(left,x+first/Bpp);
            right=std::max(right,x+last/Bpp);
            top=std::min(top,y);
            bottom=y+1;
            // One compact rectangle; widely spread or dense edits use a
            // full refresh rather than paying for both tracking and patching.
            return size_t(right-left)*(bottom-top)<=full.texels()/4;
        });
        if(completed && !right) {
            t.snapshot=memo->decoded;
            return t;
        }
        if(completed) {
            const TextureRect rect{left,top,right-left,bottom-top};
            const auto previous=memo->decoded->bytes();
            std::vector<uint8_t> rgba(previous.begin(),previous.end());
            std::vector<uint8_t> changed(rect.texels()*Bpp);
            visit(rect,[&](const uint8_t* src,unsigned x,unsigned y,unsigned count) {
                const auto compact=((y-rect.y)*rect.width+x-rect.x)*Bpp;
                std::memcpy(changed.data()+compact,src,count);
                decode(rgba.data()+offset(x,y),src,count);
                return true;
            });
            auto next=std::make_shared<const TexturePixels>(std::move(rgba));
            t.delta=TextureDelta{memo->decoded,rect};
            t.snapshot=next;
            // Publish the memo only after all guest accesses and allocations
            // succeeded. The decoded payload never aliases guest memory.
            const auto row_bytes=rect.width*Bpp;
            for(unsigned y=0;y<rect.height;++y)
                std::memcpy(memo->source.data()+source_offset(rect.x,rect.y+y),changed.data()+y*row_bytes,row_bytes);
            memo->decoded=std::move(next);
            ++ctx.texture_work.decoded;
            return t;
        }
    }
    TextureMemo next{t.width,t.height,format,remap,std::vector<uint8_t>(full.texels()*Bpp),{}};
    std::vector<uint8_t> decoded(bytes);
    visit(full,[&](const uint8_t* src,unsigned x,unsigned y,unsigned count) {
        auto at=offset(x,y);
        std::memcpy(next.source.data()+source_offset(x,y),src,count);
        decode(decoded.data()+at,src,count);
        return true;
    });
    next.decoded=std::make_shared<const TexturePixels>(std::move(decoded));
    t.snapshot=next.decoded;
    memo=std::move(next);
    ++ctx.texture_work.decoded;
    return t;
}
Texture load_texture(Ppu& p,Context& ctx) {
    switch((ctx.registers[0x1a04/4]>>8)&255) {
    case 0xa2:case 0xa3:case 0xa4:return load_linear<2>(p,ctx);
    case 0xa5:case 0xbe:return load_linear<4>(p,ctx);
    default:throw std::runtime_error("unsupported GCM texture layout");
    }
}
}

void draw_vertices(Ppu& p,Context& ctx) {
    auto r=[&](int m){return ctx.registers[m/4];};
    if(!ctx.vertex.valid.test(ctx.vertex.start)) throw std::runtime_error("invalid GCM vertex program entry");
    Frame f;
    f.width=r(0x200)>>16;f.height=r(0x204)>>16;
    auto pitch=r(0x20c),offset=r(0x210);
    if(!f.width || !f.height || f.width>4096 || f.height>4096 || pitch<4*f.width || ((pitch|offset)&3) ||
       (r(0x200)&65535) || (r(0x204)&65535) ||
       offset+uint64_t(f.height-1)*pitch+4*f.width>Context::bytes)
        throw std::runtime_error("invalid GCM render target");
    if(r(0x220)!=1 || (r(0x208)&0xff1f)!=0x108 || (r(0x194) && r(0x194)!=0xfeed0000) ||
       r(0x183c) || r(0x304) || r(0xa68) || (r(0x328) && r(0x348)))
        throw std::runtime_error("unsupported GCM draw state");
    f.x=r(0x8c0)&65535;f.y=r(0x8c4)&65535;
    if(f.x>=f.width || f.y>=f.height) return;
    f.w=std::min(f.width-f.x,r(0x8c0)>>16); f.h=std::min(f.height-f.y,r(0x8c4)>>16);
    if(!f.w || !f.h) return;
    std::optional<DepthSurface> depth;
    if(r(0xa74) || r(0x328)) {
        depth=depth_surface(ctx,f.width,f.height);
        const auto end=[](unsigned start,unsigned stride,unsigned width,unsigned height) {
            return start+uint64_t(height-1)*stride+width*4;
        };
        if(offset<end(depth->offset,depth->pitch,f.width,f.height) &&
           depth->offset<end(offset,pitch,f.width,f.height))
            throw std::runtime_error("unsupported GCM overlapping color and depth");
        if(r(0xa74)) {
            f.depth_func=r(0xa6c);
            if(f.depth_func<0x200 || f.depth_func>0x207)
                throw std::runtime_error("invalid GCM depth comparison");
            f.depth_write=r(0xa70)!=0;
        }
        if(r(0x328)) {
            f.stencil=Frame::Stencil{r(0x330),r(0x334)&255,r(0x338)&255,r(0x32c)&255,
                                     r(0x33c),r(0x340),r(0x344)};
            f.stencil_values.resize(size_t(f.w)*f.h);
        }
        f.depth.resize(size_t(f.w)*f.h);
        for(unsigned y=f.y;y<f.y+f.h;y++) {
            auto row=p.translate(Context::local+depth->offset+y*depth->pitch+4*f.x,4*f.w,MemoryManager::Read);
            auto src=p.memory.data()+row;
            for(unsigned x=0;x<f.w;++x) {
                uint32_t bits;
                std::memcpy(&bits,src+4*x,4);
                if constexpr(std::endian::native==std::endian::little) bits=std::byteswap(bits);
                const auto i=(y-f.y)*f.w+x;
                f.depth[i]=bits>>8;
                if(f.stencil) f.stencil_values[i]=bits&255;
            }
        }
    }
    auto mask=r(0x324);
    f.mask=((mask>>16)&1)|((mask>>7)&2)|((mask&1)<<2)|((mask>>21)&8);
    f.blend=r(0x310)!=0;f.src=r(0x314);f.dst=r(0x318);f.equation=r(0x320);
    f.mode=r(0x1808);
    auto shaders=translate(ctx,fragment_code(p,ctx));
    for(unsigned i=0;i<16;i++) if((shaders.vertex.inputs&(1u<<i)) && !(r(0x1740+4*i)&240))
        throw std::runtime_error("unsupported GCM missing vertex attribute");
    if(!ctx.vertex_indices.empty()) {
        ctx.inline_vertices.resize(ctx.vertex_indices.size());
        for(unsigned slot=0;slot<16;slot++) if(shaders.vertex.inputs&(1u<<slot)) {
            if(ctx.registers[0x1fc0/4]&(1u<<slot))
                throw std::runtime_error("unsupported GCM vertex frequency mode");
            for(size_t i=0;i<ctx.vertex_indices.size();i++)
                ctx.inline_vertices[i][slot]=vertex_attribute(p,ctx,slot,ctx.vertex_indices[i]);
        }
    }
    Texture tex;
    if(shaders.fragment.textures) tex=load_texture(p,ctx);
    f.rgba.resize(f.w*f.h*4);
    for(unsigned y=f.y;y<f.y+f.h;y++) {
        auto row=p.translate(Context::local+offset+y*pitch+4*f.x,4*f.w,MemoryManager::Read);
        auto src=p.memory.data()+row;
        auto dst=f.rgba.data()+4*f.w*(y-f.y);
        reorder<true>(dst,src,4*f.w);
    }
    if(const auto bytes=draw_vulkan(shaders,ctx.inline_vertices,tex,f)) {
        ++ctx.texture_work.uploads;
        ctx.texture_work.partial_uploads+=bytes<tex.pixels().size();
        ctx.texture_work.uploaded_bytes+=bytes;
    }
    for(unsigned y=f.y;y<f.y+f.h;y++) {
        auto row=p.translate(Context::local+offset+y*pitch+4*f.x,4*f.w,MemoryManager::Write);
        auto dst=p.memory.data()+row;
        auto src=f.rgba.data()+4*f.w*(y-f.y);
        reorder<false>(dst,src,4*f.w);
    }
    const bool stencil_write=f.stencil && f.stencil->write_mask;
    if(depth && (f.depth_write || stencil_write)) for(unsigned y=f.y;y<f.y+f.h;y++) {
        auto row=p.translate(Context::local+depth->offset+y*depth->pitch+4*f.x,4*f.w,MemoryManager::Write);
        auto dst=p.memory.data()+row;
        for(unsigned x=0;x<f.w;++x) {
            const auto i=(y-f.y)*f.w+x;
            auto* word=dst+4*x;
            if(f.depth_write) {
                uint32_t value=(f.depth[i]<<8)|word[3];
                if constexpr(std::endian::native==std::endian::little) value=std::byteswap(value);
                std::memcpy(word,&value,4);
            }
            if(stencil_write) word[3]=f.stencil_values[i];
        }
    }
    ctx.has_draw=ctx.draw_since_flip=true;
    if(std::getenv("NOVA_TRACE_FIFO"))
        std::fprintf(stderr,"vulkan draw vertices=%zu textured=%d\n",ctx.inline_vertices.size(),!!shaders.fragment.textures);
}
}
