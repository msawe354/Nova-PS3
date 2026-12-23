#include "gpu/vulkan/VulkanRenderer.hpp"
#include "gpu/vulkan/ScanoutConversion.hpp"
#include <vector>
#include <bit>
#include <chrono>
#include <algorithm>
#include <iostream>
using namespace nova::rsx;
namespace {
void check_scanout(unsigned w,unsigned h,unsigned out_w,unsigned out_h) {
    std::vector<uint8_t> src(4*w*h+1),dst(4*out_w*out_h+2,0x5a);
    for(size_t i=0;i<src.size();++i) src[i]=uint8_t((i*37)^(i>>8));
    // Deliberately unaligned input and output, with sentinels around the image.
    convert_scanout(std::span(src).subspan(1),w,h,dst.data()+1,out_w,out_h);
    if(dst.front()!=0x5a || dst.back()!=0x5a) throw std::runtime_error("scanout overrun");
    for(unsigned y=0;y<out_h;++y) for(unsigned x=0;x<out_w;++x) {
        auto in=1+4*((y*h/out_h)*w+x*w/out_w),out=1+4*(y*out_w+x);
        if(dst[out]!=src[in+3] || dst[out+1]!=src[in+2] || dst[out+2]!=src[in+1] || dst[out+3]!=255)
            throw std::runtime_error("incorrect scanout channel or sampling coordinate");
    }
}
Quad move(unsigned attr,unsigned out,bool end) {
    unsigned src=(0x1b<<8)|2;
    return {(1u<<30)|(63<<15),(1u<<22)|(attr<<8)|(src>>9),(src&511)<<23,
            (15<<13)|(out<<2)|unsigned(end)};
}
void setup(Context& c) {
    c.vertex.valid.set(0);c.vertex.valid.set(1);
    c.vertex.code[0]=move(0,0,false);c.vertex.code[1]=move(1,7,true);
    c.registers[0x200/4]=c.registers[0x204/4]=8<<16;
    for(auto i:{0xa20,0xa24,0xa30,0xa34}) c.registers[i/4]=std::bit_cast<uint32_t>(4.f);
    c.registers[0xa38/4]=std::bit_cast<uint32_t>(1.f);
    c.registers[0x1d60/4]=0x40;
}
}
int main(int argc,char** argv) try {
    check_scanout(1,1,1,1);
    check_scanout(17,9,17,9);
    check_scanout(1280,720,1280,720);
    check_scanout(13,7,21,19);
    check_scanout(17,9,8,3);
    Context c;
    setup(c);
    constexpr unsigned identity=(0xe4<<9),always=7<<18;
    Quad tex{(23<<24)|(4<<13)|(15<<9)|1,always|identity|1,0,0};
    auto shaders=translate(c,{&tex,1});
    if(shaders.vertex.inputs!=3 || shaders.fragment.textures!=1 ||
       shaders.fragment.inputs!=(1<<7) || shaders.vertex.words.at(0)!=0x07230203) return 1;
    auto fails=[&](Quad q) {
        try {translate(c,{&q,1});} catch(const std::runtime_error&) {return true;}
        return false;
    };
    if(!fails({1u<<24,always|identity|2,0,0}) || !fails({63u<<24,0,0,0})) return 2;
    c.vertex.valid.reset(1);
    if(!fails(tex)) return 3;
    setup(c);
    if(argc==1) return 0;
#ifdef _WIN32
    if(argc==3 && std::string_view(argv[2])=="--window") {
        if(!std::getenv("NOVA_WINDOW")) return 6;
        // First flip before any draw must also survive thread teardown.
        std::array<uint8_t,8*8*4> blank{};
        present_vulkan(blank,8,8);
    }
#endif
    std::array<Context::InlineVertex,3> v{};
    for(unsigned i=0;i<3;i++) {
        float u=i==1?2.f:0.f,w=i==2?2.f:0.f;
        v[i][0]={2*u-1,2*w-1,0,1};
        v[i][1]={u,w,0,1};
    }
    Texture t{2,2,3,3,1,1,{255,0,0,255, 0,255,0,255, 0,0,255,255, 255,255,255,255}};
    Frame f{8,8,0,0,8,8,5,15};
    f.rgba.resize(256);
    draw_vulkan(shaders,v,t,f);
    for(unsigned y=0;y<8;y++) for(unsigned x=0;x<8;x++)
        for(unsigned i=0;i<4;i++)
            if(f.rgba[4*(8*y+x)+i]!=t.rgba[4*(2*(y/4)+x/4)+i]) return 4;
    if(argc==3 && std::string_view(argv[2])=="--bench-scissor") {
        // Optional synthetic host-side microbenchmark. Not a gameplay FPS test.
        f.width=1280;f.height=720;f.w=f.h=64;f.rgba.resize(4*f.width*f.height);
        std::vector<double> times;
        for(unsigned i=0;i<81;i++) {
            f.x=(19*i)%(f.width-f.w);f.y=(13*i)%(f.height-f.h);
            auto start=std::chrono::steady_clock::now();
            draw_vulkan(shaders,v,t,f);
            auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            if(i>=9) times.push_back(ms);
        }
        std::sort(times.begin(),times.end());
        std::cout<<"1280x720, 64x64 scissor synthetic draw median_ms="<<times[times.size()/2]
                 <<" p95_ms="<<times[68]<<" (72 timed draws)\n";
        return 0;
    }
    auto original=f.rgba;
    t.rgba[0]=77;
    draw_vulkan(shaders,v,t,f);
    if(f.rgba[0]!=77 || f.rgba[4*4]!=0) return 7;
    f.mask=2;
    t.rgba[0]=255;t.rgba[1]=66;
    draw_vulkan(shaders,v,t,f);
    if(f.rgba[0]!=77 || f.rgba[1]!=66) return 8;
    f.mask=15;t.rgba[1]=0;
    draw_vulkan(shaders,v,t,f);
    if(f.rgba!=original) return 9;
    // Inline constant, half precision output, alpha blend and scissor.
    c.registers[0x1d60/4]=0;
    std::array<Quad,2> fp{Quad{(1<<24)|(15<<9)|129,always|identity|2,0,0},
                           std::bit_cast<Quad>(std::array{0.f,1.f,0.f,0.5f})};
    f.blend=true;f.src=0x03020302;f.dst=0x03030303;f.equation=0x80068006;
    f.x=f.y=1;f.w=f.h=2;f.mask=7;
    draw_vulkan(translate(c,fp),v,{},f);
    if(f.rgba[0]!=255 || f.rgba[1]!=0 || f.rgba[36]<126 || f.rgba[36]>129 ||
       f.rgba[37]<126 || f.rgba[37]>129 || f.rgba[38]!=0 || f.rgba[39]!=255) return 5;
#ifdef _WIN32
    if(argc==3) {
        if(!std::getenv("NOVA_WINDOW")) return 6;
        for(int i=0;i<6;i++) present_vulkan(f.rgba,f.width,f.height);
    }
#endif
    std::cout<<"Vulkan texture, blend and scissor readback passed\n";
    return 0;
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 10; }
