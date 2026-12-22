#include "cpu/ppu/PPU.hpp"
#include "rsx/RSXContext.hpp"
#include "rsx/shaders/ShaderProgram.hpp"
#include <bit>
#include <chrono>
#include <cstring>
#include <iostream>
#include <fstream>
#include <string_view>

namespace {
using namespace nova;
using namespace nova::rsx;
constexpr unsigned page=IoMap::page,texture=4*page,fp=9*page,vertices=0xe000;
constexpr unsigned base_color=0xff234567,cpu_color=0xffea5327,clear_color=0xff19bc43,inline_color=0xff147be0;
constexpr unsigned rendered_color=0xffffff00,transparent_color=0x20010203;
void check(bool ok,const char* what) {if(!ok) throw std::runtime_error(what);}
std::array<uint32_t,4> move(unsigned attr,unsigned out,bool end) {
    const unsigned src=(0x1b<<8)|2;
    return {(1u<<30)|(63<<15),(1u<<22)|(attr<<8)|(src>>9),(src&511)<<23,
            (15<<13)|(out<<2)|unsigned(end)};
}
struct Scene {
    Ppu p{15*page};
    Context& c;
    unsigned w,h,row,write=0x1000;
    Scene(unsigned width,unsigned height,bool reuse):
        c(*(p.sysutil.gcm.context=std::make_shared<Context>())),w(width),h(height),row(4*w) {
        c.texture_reuse=reuse;c.base=0x60000;
        p.sysutil.gcm.regions.push_back({0,0,page});
        p.sysutil.gcm.regions.push_back({13*page,page,page});
        p.vm.objects.emplace(0,VirtualAddressSpace::Object{2*page,10*page,page,c.local});
        p.vm.mappings.emplace(c.local,0);
        p.store(c.control()+4,write);
        auto buf=p.memory.data()+p.translate(c.local+texture,row*h,MemoryManager::Write);
        uint32_t color=base_color;
        if constexpr(std::endian::native==std::endian::little) color=std::byteswap(color);
        for(unsigned off=0;off<row*h;off+=4) std::memcpy(buf+off,&color,4);

        const auto vp0=move(0,0,false),vp1=move(1,7,true);
        packet({0x200b80,vp0[0],vp0[1],vp0[2],vp0[3],vp1[0],vp1[1],vp1[2],vp1[3]});
        constexpr std::array<uint32_t,4> fragment={(23u<<24)|(4u<<13)|(15u<<9)|1,
                                                  (7u<<18)|(0xe4u<<9)|1,0,0};
        for(unsigned i=0;i<4;i++) p.store(c.local+fp+4*i,std::rotl(fragment[i],16));
        const auto hw=std::bit_cast<uint32_t>(w/2.f), hh=std::bit_cast<uint32_t>(h/2.f);
        packet({0x408e4,fp|1,0x41d60,0x40,0x140200,w<<16,h<<16,0x108,row,0,
                0x40220,1,0x40324,0x01010101,0x808c0,w<<16,h<<16,
                0x80a20,hw,hh,0xc0a30,hw,hh,0x3f800000,
                0x81680,vertices|0x80000000u,(vertices+16)|0x80000000u,
                0x81740,0x2042,0x2042});
        for(unsigned i=0;i<3;i++) {
            const float u=i==1?2.f:0.f,v=i==2?2.f:0.f;
            const std::array attrib={2*u-1,2*v-1,0.f,1.f,u,v,0.f,1.f};
            for(unsigned j=0;j<attrib.size();j++)
                p.store(vertices+i*32+4*j,std::bit_cast<uint32_t>(attrib[j]));
        }
        set_texture(texture,1);
    }
    void set_texture(unsigned address,unsigned location) {
        packet({0xc1a00,address,0x0001a520u|location,0x303,
                0x41a0c,0x80000000,0x41a10,0xaae4,0x41a14,0x01010000,
                0x41a18,(w<<16)|h,0x41840,row});
    }
    void packet(std::initializer_list<uint32_t> words) {
        for(auto word:words) {p.store(write,word);write+=4;}
        p.store(c.control(),write);
        service_display(p,1);
        check(p.load(c.control()+4)==write,"FIFO did not retire");
    }
    void draw() {packet({0x41808,5,0x41814,0x02000000,0x41808,0});}
    void cpu_write(unsigned x,unsigned y,uint32_t color) {
        // Execute a real guest PPU store, not a cache invalidation callback.
        p.pc=0x600;p.store(0x600,0x91090000); // stw r8,0(r9)
        p.gpr[8]=color;p.gpr[9]=c.local+texture+y*row+x*4;
        p.step();
    }
    void rsx_clear(unsigned x,unsigned y,uint32_t color,unsigned width=1,unsigned height=1) {
        // RSX clear writes backing memory directly, not through Ppu::store.
        packet({0x40210,texture,0x808c0,(width<<16)|x,(height<<16)|y,
                0x41d90,color,0x41d94,0xf0,0x40210,0,0x808c0,w<<16,h<<16});
    }
    void cpu_fill(uint32_t color) {
        for(unsigned off=0;off<row*h;off+=4) p.store(c.local+texture+off,color);
    }
    void inline_write(unsigned x,unsigned y,uint32_t color) {
        packet({0x46188,0xfeed0000,0x86300,10,row<<16,0x4630c,texture,
                0x4a2fc,3,0x10a300,4,(y<<16)|x,0x00010001,0x00010001,0x4a400,color});
    }
    void render_into_texture(unsigned x,unsigned y) {
        constexpr unsigned paint=fp+0x100;
        constexpr std::array<uint32_t,8> constant={(1u<<24)|(15u<<9)|1,(7u<<18)|(0xe4u<<9)|2,0,0,
                                                    0x3f800000,0x3f800000,0,0x3f800000};
        for(unsigned i=0;i<constant.size();++i) p.store(c.local+paint+4*i,std::rotl(constant[i],16));
        packet({0x408e4,paint|1,0x40210,texture,0x808c0,(1u<<16)|x,(1u<<16)|y});
        draw(); // The real Vulkan attachment readback writes the underlying guest texture.
        packet({0x408e4,fp|1,0x40210,0,0x808c0,w<<16,h<<16});
    }
    uint32_t pixel(unsigned x,unsigned y) {return p.load(c.local+y*row+x*4);}
    void verify_all() {
        const auto target=p.translate(c.local,row*h,MemoryManager::Read);
        const auto source=p.translate(c.local+texture,row*h,MemoryManager::Read);
        check(std::memcmp(p.memory.data()+target,p.memory.data()+source,row*h)==0,
              "rendered pixels differ from the source texture");
    }
};

void projective_lookup() {
    Scene s(8,4,true);
    constexpr unsigned unit=7,delta=32*unit,always=7u<<18;
    s.packet({0xc1a00+delta,texture,0x0001a521,0x303,0x41a0c+delta,0x80000000,
              0x41a10+delta,0xaae4,0x41a14+delta,0x01010000,
              0x41a18+delta,(s.w<<16)|s.h,0x41840+4*unit,s.row,0x41a0c,0});
    auto color=[](unsigned x,unsigned y){return 0xff803000u+16*y+x;};
    for(unsigned y=0;y<s.h;y++) for(unsigned x=0;x<s.w;x++) s.cpu_write(x,y,color(x,y));
    for(unsigned i=0;i<3;i++) { // Z is not the 2D projective divisor. Vary W over the primitive.
        s.p.store(vertices+32*i+24,std::bit_cast<uint32_t>(0.25f));
        s.p.store(vertices+32*i+28,std::bit_cast<uint32_t>(i==1?3.f:1.f));
    }
    auto inst=[&](unsigned opcode,unsigned swizzle,unsigned kind) {
        const Quad q{(opcode<<24)|(unit<<17)|(4u<<13)|(15u<<9)|1u,always|(swizzle<<9)|kind,0,0};
        for(unsigned i=0;i<4;i++) s.p.store(s.c.local+fp+4*i,std::rotl(q[i],16));
    };
    for(unsigned opcode:{24u,23u,24u}) {
        inst(opcode,0xe4,1);s.draw();
        for(unsigned y=0;y<s.h;y++) for(unsigned x=0;x<s.w;x++) {
            // Q=1+(x+.5)/8. Divide *interpolated* UV, not the vertex attributes.
            const unsigned sx=opcode==23?x:8*(2*x+1)/(17+2*x);
            const unsigned sy=opcode==23?y:8*(2*y+1)/(17+2*x);
            check(s.pixel(x,y)==color(sx,sy),"TEX/TXP did not sample the expected interpolated texel");
        }
    }
    // TXP with an inline constant, xywz: the divisor is the negative source Z.
    inst(24,0xb4,2);
    constexpr auto literal=std::bit_cast<Quad>(std::array{-1.375f,-0.75f,-2.f,0.25f});
    for(unsigned i=0;i<4;i++) s.p.store(s.c.local+fp+16+4*i,std::rotl(literal[i],16));
    s.draw();
    for(unsigned y=0;y<s.h;y++) for(unsigned x=0;x<s.w;x++)
        check(s.pixel(x,y)==color(5,1),"TXP ignored source swizzle, literal or divisor sign");
}

void fragment_window_w() {
    Scene s(8,4,true);
    constexpr unsigned mov=(1u<<24)|(15u<<9)|1,always=7u<<18;
    for(unsigned i=0;i<3;i++) {
        const float w=i?2.f:1.f;
        const std::array<float,4> pos={(i==1?3.f:-1.f)*w,(i==2?3.f:-1.f)*w,0.f,w};
        for(unsigned j=0;j<4;j++) s.p.store(vertices+32*i+4*j,std::bit_cast<unsigned>(pos[j]));
    }
    auto source=[&](unsigned swizzle) {
        const Quad op{mov,always|(swizzle<<9)|1u,0,0}; // MOV R0, WPOS.<swizzle>
        for(unsigned j=0;j<4;j++) s.p.store(s.c.local+fp+4*j,std::rotl(op[j],16));
    };
    source(0xff);s.draw();
    check(shaders_for_draw(s.p,s.c).fragment.inputs==0,"WPOS must not consume a vertex varying");
    for(unsigned y=0;y<s.h;y++) for(unsigned x=0;x<s.w;x++) {
        // Screen-space interpolation of 1/clipW: barycentrics B=(2x+1)/32,
        // C=(2y+1)/16, and 1/W=1-(B+C)/2. No conversion lands on a UNORM tie.
        const unsigned k=64-(2*x+1)-2*(2*y+1),v=(255*k+32)/64;
        check(s.pixel(x,y)==v*0x01010101u,"fragment WPOS.w is not interpolated reciprocal clip W");
    }
    source(0xe4); // X/Y origin and pixel-center conventions aren't implemented here.
    try {(void)shaders_for_draw(s.p,s.c);throw std::runtime_error("accepted unsupported WPOS lanes");}
    catch(const std::runtime_error& e) {
        if(std::string_view(e.what())!="unsupported GCM fragment position components") throw;
    }
}

void writes_and_reuse() {
    Scene s(128,72,true);
    s.draw();s.verify_all();s.draw();
    check(s.c.texture_work.decoded==1 && s.c.texture_work.uploads==1,"unchanged texture was processed twice");
    s.cpu_write(15,16,cpu_color);s.draw();
    check(s.pixel(15,16)==cpu_color && s.c.texture_work.uploads==2,"stale texture after CPU stw");
    s.rsx_clear(32,17,clear_color);s.draw();
    check(s.pixel(32,17)==clear_color && s.pixel(15,16)==cpu_color && s.c.texture_work.uploads==3,
          "stale texture after direct RSX clear");
    s.inline_write(41,20,inline_color);s.draw();
    check(s.pixel(41,20)==inline_color && s.c.texture_work.uploads==4,"stale texture after RSX inline write");
    s.verify_all();s.draw();
    check(s.c.texture_work.decoded==4 && s.c.texture_work.uploads==4,"updated texture did not settle");
    s.render_into_texture(7,9);s.draw();
    check(s.pixel(7,9)==rendered_color && s.c.texture_work.uploads==5,
          "stale texture after Vulkan render-to-texture readback");
    s.cpu_write(15,16,transparent_color);s.draw();s.verify_all();
    // Force alpha through the sampler remap; raw source bytes are unchanged.
    s.packet({0x41a10,0xa9e4});s.draw();
    check(s.pixel(15,16)==(transparent_color|0xff000000u) &&
          s.c.texture_work.decoded==7 && s.c.texture_work.uploads==7,"changed remap was ignored");
    check(s.c.texture_work.partial_uploads==5 && s.c.texture_work.uploaded_bytes==2*s.row*s.h+5*4,
          "one-texel changes or remap did not choose the expected upload sizes");
}
void staging_and_predecessor() {
    Scene a(128,72,true);
    a.draw();
    // Width=3 creates tightly packed 12-byte host rows with nonzero offsets.
    a.cpu_write(13,17,cpu_color);
    a.cpu_write(14,17,inline_color);
    a.rsx_clear(15,18,clear_color);
    a.draw();a.verify_all();
    check(a.c.texture_work.partial_uploads==1 && a.c.texture_work.uploaded_bytes==a.row*a.h+3*2*4,
          "multi-row rectangle was not staged exactly");
    Scene b(a.w,a.h,true);
    b.cpu_write(25,25,transparent_color);b.draw();b.verify_all();
    a.cpu_write(17,19,rendered_color);a.draw();a.verify_all();
    check(a.c.texture_work.partial_uploads==1 && a.c.texture_work.uploaded_bytes==2*a.row*a.h+3*2*4,
          "renderer patched the wrong predecessor after another guest");
    a.cpu_write(0,0,rendered_color);a.cpu_write(a.w-1,a.h-1,cpu_color);
    a.draw();a.verify_all();
    check(a.c.texture_work.partial_uploads==1 && a.c.texture_work.uploaded_bytes==3*a.row*a.h+3*2*4,
          "widely separated changes did not use full refresh");
}
void replace_mapping() {
    Scene s(16,8,true);
    const auto offset=page-32;
    for(unsigned i=0;i<s.w*s.h;i++) {
        const auto address=offset+4*i;
        auto effective=s.p.sysutil.gcm.translate(address,true);
        check(bool(effective),"fixture IO region missing");
        s.p.store(*effective,base_color);
    }
    for(unsigned i=0;i<s.w*s.h;i++) s.p.store(14*page+4*i,base_color);
    s.p.store(14*page+4,clear_color);
    s.set_texture(offset,2);s.draw();
    check(s.pixel(0,0)==base_color && s.pixel(15,0)==base_color,"split texture unreadable");
    // Preserve the descriptor and the first IO page, but replace the backing
    // of only the second IO page. The cached prefix must not mask the update.
    s.p.sysutil.gcm.regions[1].ea=14*page;
    s.draw();
    check(s.pixel(0,0)==base_color && s.pixel(9,0)==clear_color && s.pixel(15,0)==base_color &&
          s.c.texture_work.decoded==2 && s.c.texture_work.partial_uploads==1 &&
          s.c.texture_work.uploaded_bytes==s.row*s.h+4,"wrong sparse update after IO remap");
    for(unsigned i=0;i<s.w*s.h;i++) s.p.store(13*page+4*i,cpu_color);
    s.p.sysutil.gcm.regions[1].ea=13*page;s.draw();
    for(unsigned y=0;y<s.h;++y) for(unsigned x=0;x<s.w;++x)
        check(s.pixel(x,y)==((y==0 && x<8)?base_color:cpu_color),"wrong dense update after IO remap");
    check(s.c.texture_work.uploads==3 && s.c.texture_work.partial_uploads==1 &&
          s.c.texture_work.uploaded_bytes==2*s.row*s.h+4,"dense IO remap did not upload the full texture");
}
void packed_textures() {
    struct Palette {
        unsigned format;
        std::array<uint16_t,5> words;
        std::array<uint32_t,5> colors;
    };
    constexpr Palette palettes[]={
        {0xa2,{0xfc00,0x03e0,0x801f,0xc210,0xffff},
              {0xffff0000,0x0000ff00,0xff0000ff,0xff848484,0xffffffff}},
        {0xa3,{0xa135,0xf08f,0x2f10,0x0000,0x7555},
              {0xaa113355,0xff0088ff,0x22ff1100,0x00000000,0x77555555}},
        {0xa4,{0xf800,0x07e0,0x001f,0x8410,0},
              {0xffff0000,0xff00ff00,0xff0000ff,0xff848284,0xff000000}}
    };
    for(const auto& pal:palettes) for(const bool cached:{false,true}) {
        Scene s(7,5,cached);
        // Local memory or mapped IO split mid-row across nonadjacent guest pages.
        const unsigned loc=cached?2:1,address=cached?page-4:texture,pitch=18;
        auto write16=[&](unsigned x,unsigned y,uint16_t word) {
            const auto pos=address+y*pitch+2*x;
            const auto ea=cached?s.p.sysutil.gcm.translate(pos,true).value():s.c.local+pos;
            auto* to=s.p.memory.data()+s.p.translate(ea,2,MemoryManager::Write);
            to[0]=word>>8;to[1]=word&255;
        };
        for(unsigned y=0;y<s.h;++y)
            for(unsigned x=0;x<pitch/2;++x)
                write16(x,y,x<s.w?pal.words[(x+y)%5]:0x5555);
        s.packet({0x81a00,address,0x10020u|(pal.format<<8)|loc,0x41840,pitch});
        auto verify=[&](bool changed,bool remapped) {
            s.draw();
            for(unsigned y=0;y<s.h;++y) for(unsigned x=0;x<s.w;++x) {
                const auto raw=pal.colors[changed && x==3 && y==4?4:(x+y)%5];
                // Swap R/B and force alpha to 1 if requested.
                const auto want=remapped?0xff000000u|((raw&255)<<16)|(raw&0xff00)|((raw>>16)&255):raw;
                check(s.pixel(x,y)==want,"packed texture: wrong endian, pitch, remap or channel");
            }
        };
        verify(false,false);verify(false,false);
        write16(3,4,pal.words[4]);verify(true,false);
        if(cached) check(s.c.texture_work.decoded==2 && s.c.texture_work.partial_uploads==1 &&
                         s.c.texture_work.uploaded_bytes==s.w*s.h*4+4,"stale or oversized packed update");
        s.packet({0x41a10,0xa96c}); // B,G,R for R,G,B; alpha from constant one.
        verify(true,true);
        s.packet({0x41840,2*s.w-2});
        try {s.draw();throw std::runtime_error("accepted short packed pitch");}
        catch(const std::runtime_error& e) {
            if(std::string_view(e.what())!="invalid GCM texture bounds") throw;
        }
        check(s.pixel(3,4)==(0xff000000u|((pal.colors[4]&255)<<16)|
              (pal.colors[4]&0xff00)|((pal.colors[4]>>16)&255)),"invalid pitch changed guest pixels");
    }
}
void export_dds(Scene& s,unsigned addr,unsigned pitch,unsigned size,unsigned fourcc) {
    // Wrap these exact guest blocks in an ordinary DDS without guest
    // row padding. Export the independently drawn guest framebuffer as RGBA.
    std::ofstream dds("blocks.dds",std::ios::binary),rgba("guest.rgba",std::ios::binary);
    std::array<uint32_t,32> header{};
    header[0]=0x20534444;header[1]=124;header[2]=0x81007;header[3]=s.h;header[4]=s.w;
    header[5]=((s.w+3)/4)*((s.h+3)/4)*size;header[19]=32;header[20]=4;header[21]=fourcc;header[27]=0x1000;
    for(auto word:header) for(unsigned i=0;i<4;++i) dds.put(char(word>>(8*i)));
    for(unsigned by=0;by<(s.h+3)/4;++by) for(unsigned bx=0;bx<(s.w+3)/4;++bx) {
        const auto ea=s.p.sysutil.gcm.translate(addr+pitch*by+size*bx,true).value();
        const auto* bytes=s.p.memory.data()+s.p.translate(ea,size,MemoryManager::Read);
        dds.write(reinterpret_cast<const char*>(bytes),size);
    }
    for(unsigned y=0;y<s.h;++y) for(unsigned x=0;x<s.w;++x) {
        const auto argb=s.pixel(x,y);
        for(auto shift:{16,8,0,24}) rgba.put(char(argb>>shift));
    }
    dds.close();rgba.close();
    check(dds.good() && rgba.good(),"could not write DDS comparison fixture");
}
void block_texture(bool export_reference=false) {
    // A 9x6 image: 3 columns and 2 rows of BC1 blocks, with a partial
    // right/bottom block. Pitch is 32 bytes (24 visible, 8 deliberately unused).
    Scene s(9,6,true);
    const unsigned addr=page-8;
    auto store=[&](unsigned bx,unsigned by,std::array<uint8_t,8> block) {
        const auto ea=s.p.sysutil.gcm.translate(addr+32*by+8*bx,true).value();
        auto* ptr=s.p.memory.data()+s.p.translate(ea,8,MemoryManager::Write);
        std::memcpy(ptr,block.data(),8);
    };
    // First endpoint red, second blue, selectors 0,1,2,3 then 3,2,1,0.
    const std::array<uint8_t,8> four={0x00,0xf8,0x1f,0x00,0xe4,0x1b,0xe4,0x1b};
    // First endpoint black <= blue; selector 3 is transparent, not opaque black.
    const std::array<uint8_t,8> alpha={0,0,30,0,0x1b,0xe4,0x1b,0xe4};
    for(unsigned by=0;by<2;by++) for(unsigned bx=0;bx<4;bx++) store(bx,by,(bx+by)%2?alpha:four);
    s.packet({0x81a00,addr,0x1a622,0x41840,32});
    constexpr unsigned p4[]={0xffff0000,0xff0000ff,0xffaa0055,0xff5500aa};
    constexpr unsigned pa[]={0xff000000,0xff0000f7,0xff00007b,0};
    auto verify=[&](bool changed) {
        s.draw();
        for(unsigned y=0;y<s.h;y++) for(unsigned x=0;x<s.w;x++) {
            const bool a=(bool((x/4+y/4)%2) != (changed && x>=8 && y>=4));
            auto idx=x%4;
            if(bool(y%2)!=a) idx=3-idx;
            check(s.pixel(x,y)==(a?pa[idx]:p4[idx]),"incorrect BC1 palette, index, pitch or edge");
        }
    };
    verify(false);verify(false);
    if(export_reference) export_dds(s,addr,32,8,0x31545844);
    // Change the clipped 1x2 bottom-right block in mapped memory.
    store(2,1,four);verify(true);
    check(s.c.texture_work.decoded==2 && s.c.texture_work.partial_uploads==1 &&
          s.c.texture_work.uploaded_bytes==9*6*4+2*4,"wrong BC1 cached update region");
    // The second mapped IO page begins after the first block. Losing it must
    // fail even after a cache hit; no partial rectangle may reach the target.
    s.p.sysutil.gcm.regions.pop_back();
    try {s.draw();throw std::runtime_error("accepted unmapped BC1 source");}
    catch(const std::runtime_error& e) {if(std::string_view(e.what())!="unmapped GCM texture") throw;}
    check(s.pixel(8,4)==p4[0] && s.c.texture_work.decoded==2,"unmapped BC1 changed completed data");
}
void block_alpha(bool bc3,bool reference=false) {
    Scene s(8,4,true);
    constexpr unsigned addr=page-16;
    constexpr uint8_t long_alpha[]={238,0,204,170,136,102,68,34};
    constexpr uint8_t short_alpha[]={10,210,50,90,130,170,0,255};
    for(unsigned bx=0;bx<2;++bx) {
        std::array<uint8_t,16> b{};
        if(bc3) {
            b[0]=bx?10:238;b[1]=bx?210:0;
            uint64_t bits=0;
            for(unsigned i=0;i<16;++i) bits|=uint64_t(i%8)<<(3*i);
            for(unsigned i=0;i<6;++i) b[2+i]=bits>>(8*i);
        } else {
            for(unsigned i=0;i<8;++i) b[i]=2*i|((2*i+1)<<4);
        }
        // color0 (black) <= color1 (white) still uses four *opaque* colors in BC2/3.
        b[10]=b[11]=255;
        b[12]=b[13]=b[14]=b[15]=0xe4;
        auto ea=s.p.sysutil.gcm.translate(addr+16*bx,true).value();
        std::memcpy(s.p.memory.data()+s.p.translate(ea,16,MemoryManager::Write),b.data(),16);
    }
    s.packet({0x81a00,addr,bc3?0x1a822u:0x1a722u,0x41840,32});s.draw();
    for(unsigned y=0;y<s.h;++y) for(unsigned x=0;x<s.w;++x) {
        const unsigned i=y*4+x%4;
        const unsigned a=bc3?(x<4?long_alpha[i%8]:short_alpha[i%8]):17*i;
        constexpr unsigned rgb[]={0,0xffffff,0x555555,0xaaaaaa};
        check(s.pixel(x,y)==((a<<24)|rgb[x%4]),"wrong BC2/3 alpha or color palette");
    }
    if(reference) export_dds(s,addr,32,16,bc3?0x35545844:0x33545844);
}
void swizzled_argb() {
    // Storage order for a 4x4 tile, listed independently of the address code.
    constexpr unsigned order[]={0,1,4,5,2,3,6,7,8,9,12,13,10,11,14,15};
    for(unsigned w:{8u,4u}) {
        const unsigned h=32/w;const bool io=w==8;
        Scene s(w,h,true);
        const unsigned addr=io?page-64:texture;
        auto color=[](unsigned n){return 0x63110203u+n*0x00030701;};
        auto store=[&](unsigned slot,unsigned value) {
            const unsigned pos=addr+4*slot;
            auto ea=io?s.p.sysutil.gcm.translate(pos,true).value():s.c.local+pos;
            s.p.store(ea,value);
        };
        for(unsigned k=0;k<32;k++) {
            unsigned x=order[k%16]%4+(io && k>=16?4:0),y=order[k%16]/4+(!io && k>=16?4:0);
            store(k,color(w*y+x));
        }
        s.packet({0x81a00,addr,io?0x18522u:0x18521u,0x41840,0});
        auto verify=[&](bool modified) {
            s.draw();
            for(unsigned y=0;y<h;y++) for(unsigned x=0;x<w;x++)
                check(s.pixel(x,y)==(modified && x==w-1 && y==h-1?cpu_color:color(y*w+x)),
                      "wrong swizzled 2D packed color or stale texel");
        };
        verify(false);verify(false);store(31,cpu_color);verify(true);
        check(s.c.texture_work.decoded==2 && s.c.texture_work.uploaded_bytes==132 &&
              s.c.texture_work.partial_uploads==1,"wrong swizzled upload region");
    }
    for(const bool tall:{false,true}) {
        const unsigned w=tall?1:8,h=tall?8:1;
        Scene s(w,h,false);
        for(unsigned k=0;k<8;k++) s.p.store(s.c.local+texture+4*k,base_color+k);
        s.packet({0x41a04,0x18521,0x41840,0});s.draw();
        for(unsigned i=0;i<8;i++) check(s.pixel(tall?0:i,tall?i:0)==base_color+i,
                                         "swizzled singleton axis lost tail bits");
    }
    // Four macrotiles, recursively enumerated instead of interleaving bits.
    // A single row can touch several 4 KiB spans in nonadjacent IO mappings.
    {
        Scene s(128,32,true);
        constexpr unsigned addr=page-8192;
        unsigned slots=0,first=0,second=0;
        auto store=[&](unsigned slot,unsigned value) {
            s.p.store(s.p.sysutil.gcm.translate(addr+4*slot,true).value(),value);
        };
        const auto quad=[&](auto&& self,unsigned x,unsigned y,unsigned side)->void {
            if(side==1) {
                if(y==16 && x==63) first=slots;
                if(y==16 && x==64) second=slots;
                store(slots++,base_color+y*128+x);return;
            }
            const auto n=side/2;
            for(auto dy:{0u,n}) for(auto dx:{0u,n}) self(self,x+dx,y+dy,n);
        };
        for(unsigned x=0;x<s.w;x+=s.h) quad(quad,x,0,s.h);
        check(slots==s.w*s.h && first<2048 && second>=2048,"invalid recursive swizzle fixture");
        s.packet({0x81a00,addr,0x18522,0x41840,0});
        for(const bool changed:{false,true}) {
            if(changed) {store(first,cpu_color);store(second,clear_color);}
            s.draw();
            for(unsigned y=0;y<s.h;y++) for(unsigned x=0;x<s.w;x++)
                check(s.pixel(x,y)==(changed && y==16 && x==63?cpu_color:
                                     changed && y==16 && x==64?clear_color:base_color+y*128+x),
                      "wrong page or macrotile in swizzled readback");
        }
        check(s.c.texture_work.partial_uploads==1 && s.c.texture_work.uploaded_bytes==16392,
              "nonadjacent swizzled bytes did not map to a two-pixel Vulkan patch");
    }
    Scene bad(7,4,true);
    bad.packet({0x41a04,0x18521,0x41840,0});
    try {bad.draw();throw std::runtime_error("accepted unsupported NPOT swizzle");}
    catch(const std::runtime_error& e) {if(std::string_view(e.what())!="unsupported GCM swizzled layout") throw;}
}
void textured_quad() {
    Scene s(8,8,false);
    // Distinct texels expose any collision between generated indices, vertex
    // attributes, texture staging and the framebuffer transfer.
    for(unsigned y=0;y<s.h;++y) for(unsigned x=0;x<s.w;++x)
        s.p.store(s.c.local+texture+4*(s.w*y+x),base_color+(y*8+x)*0x00020103);
    for(unsigned i=0;i<4;++i) {
        const float u=(i==1 || i==2)?1.f:0.f,v=i>=2?1.f:0.f;
        const std::array attrib={2*u-1,2*v-1,0.f,1.f,u,v,0.f,1.f};
        for(unsigned k=0;k<8;++k) s.p.store(vertices+32*i+4*k,std::bit_cast<unsigned>(attrib[k]));
    }
    s.packet({0x41808,8,0x41814,0x03000000,0x41808,0});
    s.verify_all();
}
void alpha_cutout() {
    Scene s(8,4,true);
    constexpr unsigned z=0x8000,seed=0x631f2347,zseed=0xffffff17;
    constexpr unsigned alpha[]={0,1,63,127,128,129,254,255};
    for(unsigned y=0;y<s.h;y++) for(unsigned x=0;x<s.w;x++)
        s.p.store(s.c.local+texture+4*(s.w*y+x),(alpha[x]<<24)|0x00913478);
    s.packet({0x40208,0x148,0x40214,z,0x4022c,s.row,0x40198,0xfeed0000,
              0xc0a6c,0x207,1,1,0x40328,1,0x4032c,0xff,
              0xc0330,0x207,0x55,0xff,0xc033c,0x1e00,0x1e00,0x1e01});
    auto run=[&](bool enabled,unsigned func,unsigned ref) {
        for(unsigned i=0;i<s.w*s.h;++i) {
            s.p.store(s.c.local+4*i,seed);s.p.store(s.c.local+z+4*i,zseed);
        }
        s.packet({0xc0304,unsigned(enabled),func,ref});s.draw();
        for(unsigned y=0;y<s.h;y++) for(unsigned x=0;x<s.w;x++) {
            unsigned a=alpha[x];
            const bool pass=!enabled || func==0x207 || (func==0x201 && a<ref) ||
                (func==0x202 && a==ref) || (func==0x203 && a<=ref) || (func==0x204 && a>ref) ||
                (func==0x205 && a!=ref) || (func==0x206 && a>=ref);
            check(s.pixel(x,y)==(pass?((a<<24)|0x00913478):seed),"wrong cutout fragment color");
            check(s.p.load(s.c.local+z+4*(y*s.w+x))==(pass?0x55u:zseed),
                  "alpha discard leaked depth/stencil updates");
        }
    };
    for(unsigned func=0x200;func<=0x207;++func) run(true,func,128);
    run(true,0x204,63);
    const auto first=translate(s.c,fragment_code(s.p,s.c)).fragment.words;
    run(true,0x204,254);
    check(first==translate(s.c,fragment_code(s.p,s.c)).fragment.words,
          "changing only alpha reference recompiled the shader");
    run(false,0xffff,0xffff); // Disabled state must ignore both alpha registers.
    // A fixed ARGB8 alpha compares after rounding to the target precision.
    // These two source floats sit strictly on opposite sides of half a unit.
    s.packet({0xc0304,1,0x202,128});
    for(auto a:{127.25f/255.f,127.75f/255.f}) {
        const std::array<uint32_t,8> literal={(1u<<24)|(15u<<9)|1,(7u<<18)|(0xe4u<<9)|2,0,0,
                                              0x3f800000,0,0,std::bit_cast<uint32_t>(a)};
        for(unsigned i=0;i<literal.size();++i)
            s.p.store(s.c.local+fp+4*i,std::rotl(literal[i],16));
        for(unsigned i=0;i<s.w*s.h;++i) s.p.store(s.c.local+4*i,seed);
        s.draw();
        for(unsigned i=0;i<s.w*s.h;++i)
            check(s.p.load(s.c.local+4*i)==(a*255>127.5f?0x80ff0000u:seed),
                  "alpha comparison ignored ARGB8 quantization");
    }
    s.packet({0x4030c,256});
    try {s.draw();throw std::runtime_error("accepted out-of-range ARGB8 alpha reference");}
    catch(const std::runtime_error& e) {
        if(std::string_view(e.what())!="unsupported GCM ARGB8 alpha reference") throw;
    }
}
void pick_texture_unit() {
    Scene s(8,4,true);
    constexpr unsigned a=texture+0x8000,io=page+0x4000,ea=13*page+0x4000;
    auto configure=[&](unsigned unit,unsigned address,unsigned format,unsigned pitch) {
        unsigned m=32*unit;
        s.packet({0xc1a00+m,address,format,0x303,0x41a0c+m,0x80000000,0x41a10+m,0xaae4,
                  0x41a14+m,0x01010000,0x41a18+m,(s.w<<16)|s.h,0x41840+4*unit,pitch});
    };
    configure(7,a,0x1a421,24);configure(15,io,0x1a522,44);
    const unsigned colors[]={0xffff0000,0xff00ff00,0xff0000ff,0xffffffff};
    constexpr uint16_t packed[]={0xf800,0x07e0,0x001f,0xffff};
    for(unsigned y=0;y<s.h;y++) for(unsigned x=0;x<s.w;x++) {
        const unsigned idx=(x+y)%4,addr=s.c.local+a+24*y+2*x;
        auto* half=s.p.memory.data()+s.p.translate(addr,2,MemoryManager::Write);
        half[0]=packed[idx]>>8;half[1]=packed[idx]&255;
        s.p.store(ea+44*y+4*x,transparent_color+x+16*y);
    }
    auto program=[&](unsigned first,unsigned second) {
        for(unsigned i=0;i<2;++i) {
            const std::array q={(23u<<24)|((i?second:first)<<17)|(4u<<13)|(15u<<9)|i,
                                 (7u<<18)|(0xe4u<<9)|1,0u,0u};
            for(unsigned j=0;j<4;++j) s.p.store(s.c.local+fp+16*i+4*j,std::rotl(q[j],16));
        }
    };
    s.packet({0x41a0c,0}); // No fallback to unit 0.
    for(unsigned unit:{7u,15u,7u}) {
        program(unit,unit);s.draw();
        for(unsigned y=0;y<s.h;y++) for(unsigned x=0;x<s.w;x++)
            check(s.pixel(x,y)==(unit==7?colors[(x+y)%4]:transparent_color+x+16*y),
                  "TEX used wrong unit's address, format or pitch");
    }
    auto mixed=[&](unsigned first,unsigned second,unsigned opcode=2) {
        constexpr unsigned sw=0xe4u<<9,always=7u<<18;
        const std::array<Quad,3> ops{{
            {(23u<<24)|(first<<17)|(4u<<13)|(15u<<9)|2u,always|sw|1,0,0}, // TEX r1
            {(23u<<24)|(second<<17)|(4u<<13)|(15u<<9),always|sw|1,0,0}, // TEX r0
            {(opcode<<24)|(15u<<9)|1u,always|sw|4,sw,0} // MUL or DST r0, r1, r0
        }};
        for(unsigned i=0;i<ops.size();++i) for(unsigned j=0;j<4;++j)
            s.p.store(s.c.local+fp+16*i+4*j,std::rotl(ops[i][j],16));
    };
    auto verify=[&] {
        for(unsigned y=0;y<s.h;++y) for(unsigned x=0;x<s.w;++x)
            check(s.pixel(x,y)==(colors[(x+y)%4]&s.p.load(ea+44*y+4*x)),
                  "two-sampler fragment did not multiply the guest textures");
    };
    mixed(7,15);s.draw();verify();
    const auto before=s.c.texture_work;
    s.draw();verify();
    check(s.c.texture_work.uploads==before.uploads,"unchanged pair uploaded again");
    s.p.store(ea+44+4,0xffed2c8f);s.draw();verify();
    check(s.c.texture_work.uploads==before.uploads+1 &&
          s.c.texture_work.partial_uploads==before.partial_uploads+1 &&
          s.c.texture_work.uploaded_bytes==before.uploaded_bytes+4,"lost per-sampler patch");
    mixed(15,7);s.draw();verify();
    // DST is deliberately asymmetric: blue must be from the first source,
    // and alpha from the second. MUL alone cannot expose reversed bindings.
    for(bool reverse:{false,true}) {
        mixed(reverse?15:7,reverse?7:15,7);s.draw();
        for(unsigned y=0;y<s.h;++y) for(unsigned x=0;x<s.w;++x) {
            const auto c1=colors[(x+y)%4],c2=s.p.load(ea+44*y+4*x);
            const auto lhs=reverse?c2:c1,rhs=reverse?c1:c2;
            const auto expected=(rhs&0xff000000)|0xff0000|(lhs&rhs&0xff00)|(lhs&0xff);
            check(s.pixel(x,y)==expected,"wrong descriptor order for asymmetric two-sampler fragment");
        }
    }
    // A third distinct sampler is not implemented. Do not alias it to another binding.
    s.p.store(s.c.local+fp+32,std::rotl((23u<<24)|(2u<<17)|(4u<<13)|(15u<<9)|1u,16));
    try {(void)shaders_for_draw(s.p,s.c);throw std::runtime_error("accepted unsupported third sampler");}
    catch(const std::runtime_error& e) {
        if(std::string_view(e.what())!="unsupported GCM simultaneous texture units") throw;
    }
}
void bench(bool partial,bool dense) {
    Scene s(1280,720,true);
    s.c.texture_partial=partial;
    constexpr unsigned draws=24;
    using Clock=std::chrono::steady_clock;
    Clock::duration time{},updates{};
    for(unsigned i=0;i<draws;i++) {
        if(i==draws/3) {
            if(dense) s.cpu_fill(cpu_color);
            else s.cpu_write(600,300,cpu_color);
        }
        if(i==2*draws/3) {
            if(dense) s.rsx_clear(0,0,clear_color,s.w,s.h);
            else s.rsx_clear(620,320,clear_color);
        }
        const auto before=Clock::now();
        s.draw();
        const auto elapsed=Clock::now()-before;
        time+=elapsed;
        if(i==draws/3 || i==2*draws/3) updates+=elapsed;
        const auto first=i<draws/3?base_color:(dense && i>=2*draws/3?clear_color:cpu_color);
        const auto second=i<2*draws/3?(dense && i>=draws/3?cpu_color:base_color):clear_color;
        check(s.pixel(600,300)==first && s.pixel(620,320)==second,"invalid 720p readback");
        // Pixel verification is deliberately outside the timed draw.
        s.verify_all();
    }
    const auto& stats=s.c.texture_work;
    const bool patched=partial && !dense;
    constexpr uint64_t full=1280ull*720*4;
    check(stats.decoded==3 && stats.uploads==3 && stats.partial_uploads==(patched?2u:0u) &&
          stats.uploaded_bytes==(patched?full+8:3*full),"wrong 720p texture work counters");
    std::cout<<(dense?"dense":"sparse")<<' '<<(partial?"rect":"whole")
             <<" draws="<<draws<<" uploads="<<stats.uploads<<" partial_uploads="<<stats.partial_uploads
             <<" uploaded_bytes="<<stats.uploaded_bytes
             <<" update_ms="<<std::chrono::duration<double,std::milli>(updates).count()
             <<" wall_ms="<<std::chrono::duration<double,std::milli>(time).count()<<'\n';
}
}
int main(int argc,char** argv) try {
    if(argc==2 && std::string_view(argv[1])=="--bc1-reference") block_texture(true);
    else if(argc==2 && std::string_view(argv[1])=="--bc2-reference") block_alpha(false,true);
    else if(argc==2 && std::string_view(argv[1])=="--bc3-reference") block_alpha(true,true);
    else if(argc==2 && std::string_view(argv[1])=="--wpos") fragment_window_w();
    else if(argc==2 && std::string_view(argv[1])=="--txp") projective_lookup();
    else if(argc==2 && std::string_view(argv[1])=="--benchmark") {
        Scene warm(1280,720,false);warm.draw();
        for(bool dense:{false,true})
            for(unsigned i=0;i<5;i++) {bench(i&1,dense);bench(!(i&1),dense);}
    } else {
        fragment_window_w();
        projective_lookup();
        writes_and_reuse();
        staging_and_predecessor();
        replace_mapping();
        packed_textures();
        block_texture();
        block_alpha(false);block_alpha(true);swizzled_argb();textured_quad();alpha_cutout();pick_texture_unit();
    }
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
