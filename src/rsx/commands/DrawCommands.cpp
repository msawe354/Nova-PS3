#include "gpu/vulkan/VulkanRenderer.hpp"
#include "cpu/ppu/PPU.hpp"
#include "rsx/commands/MappedColorTarget.hpp"
#include "rsx/texture/SwizzledRows.hpp"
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
// S3TC endpoints and selector fields are little-endian within each guest
// block. BC2/BC3 prefix the common color block with eight bytes of alpha.
void decode_bc(const uint8_t* block,unsigned kind,uint8_t* image,unsigned w,unsigned h,
               unsigned bx,unsigned by,const unsigned (&map)[4]) {
    const bool bc1=kind==0xa6,bc3=kind==0xa8;
    const auto* color=block+(bc1?0:8);
    const unsigned a=color[0]|(unsigned(color[1])<<8),b=color[2]|(unsigned(color[3])<<8);
    const bool four_color=!bc1 || a>b;
    constexpr unsigned four[4][2]={{1,0},{0,1},{2,1},{1,2}};
    constexpr unsigned three[4][2]={{1,0},{0,1},{1,1},{0,0}};
    const auto& weights=four_color?four:three;
    std::array<std::array<uint8_t,6>,4> palette{};
    for(unsigned i=0;i<4;++i) {
        auto& c=palette[i]; // A,R,G,B,zero,one for the normal RSX channel remap
        c[5]=255;
        if(i==3 && !four_color) continue;
        c[0]=255;
        const auto [wa,wb]=weights[i];
        for(unsigned channel=1;channel<=3;++channel) {
            const unsigned shift=channel==1?11:channel==2?5:0, max=channel==2?63:31;
            const unsigned sum=wa*((a>>shift)&max)+wb*((b>>shift)&max);
            const unsigned divisor=max*(wa+wb);
            c[channel]=(sum*255+divisor/2)/divisor;
        }
    }
    std::array<uint8_t,8> alpha{};
    uint64_t indices=0;
    if(bc3) {
        alpha[0]=block[0];alpha[1]=block[1];
        const unsigned divisor=alpha[0]>alpha[1]?7:5;
        for(unsigned k=1;k<divisor;++k)
            alpha[k+1]=((divisor-k)*alpha[0]+k*alpha[1]+divisor/2)/divisor;
        if(divisor==5) {alpha[6]=0;alpha[7]=255;}
        for(unsigned i=0;i<6;++i) indices|=uint64_t(block[2+i])<<(8*i);
    }
    for(unsigned j=0;j<4 && 4*by+j<h;++j) for(unsigned i=0;i<4 && 4*bx+i<w;++i) {
        const auto pos=4*j+i;
        auto c=palette[(color[4+j]>>(2*i))&3];
        if(bc3) c[0]=alpha[(indices>>(3*pos))&7];
        else if(!bc1) c[0]=17*((block[pos/2]>>(4*(pos%2)))&15);
        auto* out=image+4*((4*by+j)*w+4*bx+i);
        for(unsigned lane:map) *out++=c[lane];
    }
}
// Guest rows are counted in units (texels or 4x4 compressed blocks).
// The Vulkan upload and its dirty rectangle are always expressed in RGBA8 texels.
template<unsigned UnitBytes,unsigned Side=1,bool Swizzled=false>
Texture load_layout(Ppu& p,Context& ctx,unsigned unit,unsigned slot) {
    // The control-3 (pitch) bank advances 4 bytes per unit; the other
    // texture methods form distinct 32-byte descriptors.
    auto r=[&](unsigned m) {return ctx.registers[(m+unit*(m==0x1840?4:32))/4];};
    unsigned format=r(0x1a04),location=format&3,kind=(format>>8)&255;
    unsigned pitch=r(0x1840)&0xfffff,remap=r(0x1a10),address=r(0x1a00);
    Texture t;
    t.width=r(0x1a18)>>16;t.height=r(0x1a18)&65535;
    t.s=r(0x1a08)&15;t.t=(r(0x1a08)>>8)&15;
    t.min=(r(0x1a14)>>16)&7;t.mag=(r(0x1a14)>>24)&7;
    if(!(r(0x1a0c)>>31) || (location!=1 && location!=2) || ((format>>4)&15)!=2 ||
       (remap>>16) || (format&4) || (format>>16)!=1)
        throw std::runtime_error("unsupported GCM texture layout");
    const TextureRect full{0,0,(t.width+Side-1)/Side,(t.height+Side-1)/Side};
    if constexpr(Swizzled) {
        static_assert(Side==1 && UnitBytes==4);
        // PSL1GHT preserves the caller's pitch even for SWZ. Some open
        // applications provide the nominal byte width; it is not a row stride.
        if((pitch && pitch!=t.width*UnitBytes) || !std::has_single_bit(t.width) || !std::has_single_bit(t.height))
            throw std::runtime_error("unsupported GCM swizzled layout");
        pitch=t.width*4; // linear-equivalent size for the overall bounds check only
    }
    if(!t.width || !t.height || t.width>4096 || t.height>4096 || pitch<full.width*UnitBytes ||
       ((pitch|address)&(UnitBytes-1)) || address+uint64_t(full.height-1)*pitch+full.width*UnitBytes>
            (location==1?Context::bytes:IoMap::limit))
        throw std::runtime_error("invalid GCM texture bounds");
    unsigned map[4];
    for(unsigned i=0;i<4;i++) {
        auto mode=(remap>>(8+i*2))&3;
        if(mode==3) throw std::runtime_error("invalid GCM texture remap");
        map[(i+3)&3]=mode==2?(remap>>(2*i))&3:4+mode;
    }
    auto visit=[&](TextureRect region,auto consume) {
        if constexpr(Swizzled) return visit_swizzled_argb(p,location,address,t.width,t.height,region,consume);
        for(unsigned y=region.y;y<region.y+region.height;++y) {
            unsigned x=region.x;
            unsigned pos=address+y*pitch+UnitBytes*x;
            for(unsigned left=region.width*UnitBytes;left;) {
                // Translate current mappings at every use, including aliases
                // and rows crossing separately backed IO/page boundaries.
                unsigned bytes=std::min(left,4096-(pos&4095));
                auto ea=location==1?std::optional<uint32_t>(Context::local+pos):p.sysutil.gcm.translate(pos,true);
                if(!ea) throw std::runtime_error("unmapped GCM texture");
                auto src=p.memory.data()+p.translate(*ea,bytes,MemoryManager::Read);
                if(!consume(src,x,y,bytes)) return false;
                left-=bytes;pos+=bytes;x+=bytes/UnitBytes;
            }
        }
        return true;
    };
    const auto decode=[&](uint8_t* image,unsigned x,unsigned y,const uint8_t* src,unsigned bytes) {
        auto* dst=image+(y*Side*t.width+x*Side)*4;
        if constexpr(Side==4) {
            for(unsigned i=0;i<bytes;i+=UnitBytes)
                decode_bc(src+i,kind,image,t.width,t.height,x+i/UnitBytes,y,map);
        } else if constexpr(UnitBytes==2) {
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
    const auto source_offset=[&](unsigned x,unsigned y) {return (y*full.width+x)*UnitBytes;};
    const size_t bytes=size_t(t.width)*t.height*4;
    auto& memo=ctx.texture_memos.at(slot);
    constexpr unsigned max_memo_bytes=16u<<20;
    if(!ctx.texture_reuse || bytes>max_memo_bytes) {
        memo.reset();
        t.rgba.resize(bytes);
        visit(full,[&](const uint8_t* src,unsigned x,unsigned y,unsigned count) {
            decode(t.rgba.data(),x,y,src,count);
            return true;
        });
        ++ctx.texture_work.decoded;
        return t;
    }

    // Current RSX calls are synchronous and the guest cannot run during this
    // draw. Compare actual source bytes, regardless of their producer.
    if(memo && memo->width==t.width && memo->height==t.height &&
       memo->format==format && memo->remap==remap) {
        unsigned left=full.width,top=full.height,right=0,bottom=0;
        const auto completed=visit(full,[&](const uint8_t* src,unsigned x,unsigned y,unsigned count) {
            const auto* old=memo->source.data()+source_offset(x,y);
            if(std::memcmp(old,src,count)==0) return true;
            if(!ctx.texture_partial) return false;
            unsigned first=0,last=count;
            // This chunk differs; at least one guest texel is different.
            while(first<last && std::memcmp(old+first,src+first,UnitBytes)==0) first+=UnitBytes;
            while(last>first && std::memcmp(old+last-UnitBytes,src+last-UnitBytes,UnitBytes)==0) last-=UnitBytes;
            if(first==last) return true;
            left=std::min(left,x+first/UnitBytes);
            right=std::max(right,x+last/UnitBytes);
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
            std::vector<uint8_t> changed(rect.texels()*UnitBytes);
            visit(rect,[&](const uint8_t* src,unsigned x,unsigned y,unsigned count) {
                const auto compact=((y-rect.y)*rect.width+x-rect.x)*UnitBytes;
                std::memcpy(changed.data()+compact,src,count);
                decode(rgba.data(),x,y,src,count);
                return true;
            });
            auto next=std::make_shared<const TexturePixels>(std::move(rgba));
            const TextureRect pixels{Side*left,Side*top,std::min(Side*right,t.width)-Side*left,
                                     std::min(Side*bottom,t.height)-Side*top};
            t.delta=TextureDelta{memo->decoded,pixels};
            t.snapshot=next;
            // Publish the memo only after all guest accesses and allocations
            // succeeded. The decoded payload never aliases guest memory.
            const auto row_bytes=rect.width*UnitBytes;
            for(unsigned y=0;y<rect.height;++y)
                std::memcpy(memo->source.data()+source_offset(rect.x,rect.y+y),changed.data()+y*row_bytes,row_bytes);
            memo->decoded=std::move(next);
            ++ctx.texture_work.decoded;
            return t;
        }
    }
    TextureMemo next{t.width,t.height,format,remap,std::vector<uint8_t>(full.texels()*UnitBytes),{}};
    std::vector<uint8_t> decoded(bytes);
    visit(full,[&](const uint8_t* src,unsigned x,unsigned y,unsigned count) {
        std::memcpy(next.source.data()+source_offset(x,y),src,count);
        decode(decoded.data(),x,y,src,count);
        return true;
    });
    next.decoded=std::make_shared<const TexturePixels>(std::move(decoded));
    t.snapshot=next.decoded;
    memo=std::move(next);
    ++ctx.texture_work.decoded;
    return t;
}
Texture load_texture(Ppu& p,Context& ctx,unsigned unit,unsigned slot) {
    switch((ctx.registers[(0x1a04+32*unit)/4]>>8)&255) {
    case 0x85:return load_layout<4,1,true>(p,ctx,unit,slot);
    case 0xa6:return load_layout<8,4>(p,ctx,unit,slot);
    case 0xa7:case 0xa8:return load_layout<16,4>(p,ctx,unit,slot);
    case 0xa2:case 0xa3:case 0xa4:return load_layout<2>(p,ctx,unit,slot);
    case 0xa5:case 0xbe:return load_layout<4>(p,ctx,unit,slot);
    default:throw std::runtime_error("unsupported GCM texture layout");
    }
}
}

void draw_vertices(Ppu& p,Context& ctx) {
    auto r=[&](int m){return ctx.registers[m/4];};
    Frame f;
    if(!ctx.restart_positions.empty()) {
        unsigned first=0;
        const auto size=static_cast<unsigned>(ctx.vertex_indices.size());
        const unsigned mode=r(0x1808);
        auto run=[&](unsigned length) {
            // A list never carries its incomplete trailing group across a
            // restart; an odd last quad-strip vertex has no partner.
            if(mode==5) length-=length%3;
            else if(mode==8) length-=length%4;
            else if(mode==9) length-=length%2;
            if(length>=(mode>=8?4u:3u)) f.restarted.push_back({first,length});
        };
        for(auto stop:ctx.restart_positions) {
            if(stop<first || stop>=size) throw std::runtime_error("invalid GCM primitive restart range");
            run(stop-first);
            first=stop+1;
        }
        run(size-first);
        if(f.restarted.empty()) return;
    }
    if(!ctx.vertex.valid.test(ctx.vertex.start)) throw std::runtime_error("invalid GCM vertex program entry");
    f.width=r(0x200)>>16;f.height=r(0x204)>>16;
    auto pitch=r(0x20c),offset=r(0x210),dma=r(0x194);
    const bool host=dma==0xfeed0001;
    if(!f.width || !f.height || f.width>4096 || f.height>4096 || pitch<4*f.width || ((pitch|offset)&3) ||
       (r(0x200)&65535) || (r(0x204)&65535) ||
       offset+uint64_t(f.height-1)*pitch+4*f.width>(host?IoMap::limit:Context::bytes))
        throw std::runtime_error("invalid GCM render target");
    const auto color_format=r(0x208)&0xff1f;
    const bool xrgb=color_format==0x105; // X8R8G8B8_O8R8G8B8, linear
    if(r(0x220)!=1 || (!xrgb && color_format!=0x108) || (dma && dma!=0xfeed0000 && !host) ||
       r(0xa68))
        throw std::runtime_error("unsupported GCM draw state");
    f.x=r(0x8c0)&65535;f.y=r(0x8c4)&65535;
    if(f.x>=f.width || f.y>=f.height) return;
    f.w=std::min(f.width-f.x,r(0x8c0)>>16); f.h=std::min(f.height-f.y,r(0x8c4)>>16);
    if(!f.w || !f.h) return;
    if(r(0x183c) || (r(0x328) && r(0x348))) {
        const auto winding=r(0x1834);
        if(winding!=0x900 && winding!=0x901)
            throw std::runtime_error("unsupported GCM unspecified or invalid face winding");
        f.clockwise_front=winding==0x900;
    }
    if(r(0x183c)) switch(r(0x1830)) {
    case 0x404:f.cull=Frame::Cull::Front;break;
    case 0x405:f.cull=Frame::Cull::Back;break;
    case 0x408:f.cull=Frame::Cull::Both;break;
    default:throw std::runtime_error("invalid GCM cull face");
    }
    std::optional<MappedColorTarget> mapped;
    if(host) mapped.emplace(p,ctx,offset,pitch,f.x,f.y,f.w,f.h);
    std::optional<DepthSurface> depth;
    if(r(0xa74) || r(0x328)) {
        depth=depth_surface(ctx,f.width,f.height);
        const auto end=[](unsigned start,unsigned stride,unsigned width,unsigned height) {
            return start+uint64_t(height-1)*stride+width*4;
        };
        if(!mapped && offset<end(depth->offset,depth->pitch,f.width,f.height) &&
           depth->offset<end(offset,pitch,f.width,f.height))
            throw std::runtime_error("unsupported GCM overlapping color and depth");
        if(r(0xa74)) {
            f.depth_func=r(0xa6c);
            if(f.depth_func<0x200 || f.depth_func>0x207)
                throw std::runtime_error("invalid GCM depth comparison");
            f.depth_write=r(0xa70)!=0;
        }
        if(r(0x328)) {
            auto state=[&](unsigned bank) {
                return Frame::Stencil{r(bank+4),r(bank+8)&255,r(bank+12)&255,r(bank)&255,
                                      r(bank+16),r(bank+20),r(bank+24)};
            };
            f.stencil=state(0x32c);
            if(r(0x348)) f.back_stencil=state(0x34c);
            f.stencil_values.resize(size_t(f.w)*f.h);
        }
        if(mapped) mapped->check_depth(p,*depth,f.x,f.y,f.w,f.h,f.depth_write || f.writes_stencil());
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
    f.blend=r(0x310)!=0;f.src=r(0x314);f.dst=r(0x318);f.equation=r(0x320);f.blend_constant=r(0x31c);
    if(xrgb) {
        // The guest X byte is not an alpha channel. Mask its writes so raw
        // storage survives. For RGB blending the destination is always opaque;
        // do not substitute one for the fragment's independent source alpha.
        f.mask&=7;
        const auto opaque_dst=[](unsigned factors) {
            unsigned rgb=factors&0xffff;
            if(rgb==0x304) rgb=1;                     // DST_ALPHA
            else if(rgb==0x305 || rgb==0x308) rgb=0; // ONE_MINUS_DST_ALPHA or SRC_ALPHA_SATURATE
            return (factors&0xffff0000u)|rgb;
        };
        f.src=opaque_dst(f.src);f.dst=opaque_dst(f.dst);
    }
    if(r(0x304)) {
        f.alpha_reference=r(0x30c);
        if(f.alpha_reference>255) throw std::runtime_error("unsupported GCM ARGB8 alpha reference");
    }
    f.mode=r(0x1808);
    const auto shaders=shaders_for_draw(p,ctx);
    for(unsigned i=0;i<16;i++) if((shaders.vertex.inputs&(1u<<i)) && !(r(0x1740+4*i)&240))
        throw std::runtime_error("unsupported GCM missing vertex attribute");
    if(!ctx.vertex_indices.empty()) {
        ctx.inline_vertices.resize(ctx.vertex_indices.size());
        for(unsigned slot=0;slot<16;slot++) if(shaders.vertex.inputs&(1u<<slot)) {
            if(ctx.registers[0x1fc0/4]&(1u<<slot))
                throw std::runtime_error("unsupported GCM vertex frequency mode");
            auto fetch=[&](size_t first,size_t n) {
                for(size_t i=first;i<first+n;++i)
                    ctx.inline_vertices[i][slot]=vertex_attribute(p,ctx,slot,ctx.vertex_indices[i]);
            };
            if(f.restarted.empty()) fetch(0,ctx.vertex_indices.size());
            else for(const auto& strip:f.restarted) fetch(strip.first,strip.count);
        }
    }
    std::array<Texture,Context::max_draw_textures> textures;
    const unsigned texture_count=std::popcount(shaders.fragment.textures);
    for(unsigned slot=0;slot<texture_count;++slot)
        textures[slot]=load_texture(p,ctx,shaders.fragment.texture_units[slot],slot);
    f.rgba.resize(f.w*f.h*4);
    if(mapped) mapped->read(p,[&](const uint8_t* src,unsigned pos,unsigned n){reorder<true>(f.rgba.data()+pos,src,n);});
    else for(unsigned y=f.y;y<f.y+f.h;y++) {
        auto row=p.translate(Context::local+offset+y*pitch+4*f.x,4*f.w,MemoryManager::Read);
        auto src=p.memory.data()+row;
        auto dst=f.rgba.data()+4*f.w*(y-f.y);
        reorder<true>(dst,src,4*f.w);
    }
    const auto work=draw_vulkan_textures(shaders,ctx.inline_vertices,std::span(textures).first(texture_count),f);
    ctx.command_setups+=work.command_setups;
    ctx.texture_work.uploads+=work.count;
    ctx.texture_work.partial_uploads+=work.partial;
    ctx.texture_work.uploaded_bytes+=work.bytes;
    ctx.texture_work.descriptor_sets+=work.sets;
    ctx.texture_work.descriptor_writes+=work.writes;
    ctx.texture_work.sampler_creations+=work.samplers;
    if(mapped) mapped->write(p,[&](uint8_t* dst,unsigned pos,unsigned n){reorder<false>(dst,f.rgba.data()+pos,n);});
    else for(unsigned y=f.y;y<f.y+f.h;y++) {
        auto row=p.translate(Context::local+offset+y*pitch+4*f.x,4*f.w,MemoryManager::Write);
        auto dst=p.memory.data()+row;
        auto src=f.rgba.data()+4*f.w*(y-f.y);
        reorder<false>(dst,src,4*f.w);
    }
    const bool stencil_write=f.writes_stencil();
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
