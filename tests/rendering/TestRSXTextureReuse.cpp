#include "cpu/ppu/PPU.hpp"
#include "rsx/RSXContext.hpp"
#include <bit>
#include <chrono>
#include <cstring>
#include <iostream>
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
    void rsx_clear(unsigned x,unsigned y,uint32_t color) {
        // RSX clear writes backing memory directly, not through Ppu::store.
        packet({0x40210,texture,0x808c0,(1u<<16)|x,(1u<<16)|y,
                0x41d90,color,0x41d94,0xf0,0x40210,0,0x808c0,w<<16,h<<16});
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
    for(unsigned i=0;i<s.w*s.h;i++) s.p.store(14*page+4*i,clear_color);
    s.set_texture(offset,2);s.draw();
    check(s.pixel(0,0)==base_color && s.pixel(15,0)==base_color,"split texture unreadable");
    // Preserve the descriptor and the first IO page, but replace the backing
    // of only the second IO page. The cached prefix must not mask the update.
    s.p.sysutil.gcm.regions[1].ea=14*page;
    s.draw();
    check(s.pixel(0,0)==base_color && s.pixel(15,0)==clear_color &&
          s.c.texture_work.decoded==2 && s.c.texture_work.uploads==2,"stale texture after IO remap");
}
void bench(bool reuse) {
    Scene s(1280,720,reuse);
    constexpr unsigned draws=24;
    using Clock=std::chrono::steady_clock;
    Clock::duration time{};
    for(unsigned i=0;i<draws;i++) {
        if(i==draws/3) s.cpu_write(600,300,cpu_color);
        if(i==2*draws/3) s.rsx_clear(620,320,clear_color);
        const auto before=Clock::now();
        s.draw();
        time+=Clock::now()-before;
        check(s.pixel(600,300)==(i<draws/3?base_color:cpu_color) &&
              s.pixel(620,320)==(i<2*draws/3?base_color:clear_color),"invalid 720p readback");
        // Pixel verification is deliberately outside the timed draw.
        s.verify_all();
    }
    const auto& stats=s.c.texture_work;
    const auto want=reuse?3u:draws;
    check(stats.decoded==want && stats.uploads==want && stats.uploaded_bytes==want*1280ull*720*4,
          "wrong 720p texture work counters");
    std::cout<<(reuse?"reused":"baseline")<<" draws="<<draws<<" decoded="<<stats.decoded<<" uploads="<<stats.uploads
             <<" uploaded_bytes="<<stats.uploaded_bytes<<" wall_ms="
             <<std::chrono::duration<double,std::milli>(time).count()<<'\n';
}
}
int main(int argc,char** argv) try {
    if(argc==2 && std::string_view(argv[1])=="--benchmark") {
        Scene warm(1280,720,false);warm.draw();
        for(unsigned i=0;i<5;i++) {bench(i&1);bench(!(i&1));}
    } else {
        writes_and_reuse();
        replace_mapping();
    }
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
