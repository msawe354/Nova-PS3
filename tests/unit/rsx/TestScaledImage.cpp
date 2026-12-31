#include "cpu/ppu/PPU.hpp"
#include "rsx/RSXContext.hpp"
#include <algorithm>
#include <iostream>
#include <string_view>

using namespace nova;
using namespace nova::rsx;
namespace {
void check(bool c,const char* what) { if(!c) throw std::runtime_error(what); }
constexpr unsigned dst=128,src=4096,pitch=256,size=(2u<<16)|5u;
struct Fixture {
    Ppu p{8192};
    Context c;
    Fixture() {
        p.vm.objects.emplace(0,VirtualAddressSpace::Object{0,8192,65536,Context::local});
        p.vm.mappings.emplace(Context::local,0);
        for(unsigned i=0;i<p.memory.size();i++) p.memory[i]=uint8_t(i*7+i/257);
        set(0xc184,0xfeed0000);set(0x6188,0xfeed0000);set(0xc198,0x313371c3);
        set(0x6300,10);set(0x6304,pitch*0x10001u);set(0x630c,dst);
        set(0xc2fc,1);set(0xc300,4);set(0xc304,3);set(0xc308,3);set(0xc30c,size);
        set(0xc310,3);set(0xc314,size);set(0xc318,1u<<20);set(0xc31c,1u<<20);
        set(0xc400,(2u<<16)|16u);set(0xc404,(2u<<16)|20u);set(0xc408,src);
    }
    void set(unsigned m,unsigned v) {image_transfer(p,c,m,v);}
    void reject(unsigned input_point=0) {
        const auto old=p.memory;
        const auto line=p.reservations.reserve(dst+12,p.memory);
        bool failed=false;
        try {set(0xc40c,input_point);} catch(const std::exception&) {failed=true;}
        check(failed,"silently accepted unsupported blit");
        check(p.memory==old && line->valid,"failed blit wrote or touched a reservation");
    }
};
}
int main() try {
    Fixture f;
    auto old=f.p.memory,expected=old;
    for(unsigned y=0;y<2;y++) std::copy_n(old.begin()+src+20*y,20,expected.begin()+dst+12+pitch*y);
    const auto a=f.p.reservations.reserve(dst,f.p.memory),b=f.p.reservations.reserve(dst+128,f.p.memory);
    const auto source=f.p.reservations.reserve(src,f.p.memory);
    f.set(0xc40c,0);
    check(f.p.memory==expected && !a->valid && b->valid && source->valid,"byte order, padding or invalidation");
    check(!f.c.has_draw && !f.c.draw_since_flip,"blit marked a 3D draw");
    f.p.memory[src]=99;f.set(0xc40c,0);check(f.p.memory[dst+12]==99,"stale reused image");
    const std::pair<unsigned,unsigned> invalid[]={
        {0xc184,0xfeed0001},{0x6188,0xfeed0001},{0xc198,0},{0x6300,11},{0xc2fc,0},{0xc300,3},{0xc304,4},
        {0xc308,0},{0xc30c,16},{0xc310,5},{0xc314,0},{0xc318,2u<<20},{0xc31c,0},
        {0xc400,0x00010010},{0xc400,0x00020004},{0xc404,0x01020014},{0xc404,0x00010014},
        {0xc404,0x00020010},{0xc404,0x00020015},{0x6304,16u<<16},{0xc408,src+1},
        {0xc408,Context::bytes-20},{0x630c,Context::bytes-100},{0xc408,8192-20},{0x630c,8192-200},
        {0xc408,dst+12}};
    for(auto [m,v]:invalid) {Fixture n;n.set(m,v);n.reject();}
    {Fixture n;n.reject(1);}
    {Fixture n;n.p.vm.objects.at(0).read_only=true;n.reject();}
    {Fixture n;n.c.tiles[0]=Context::Tile{0,src+20,8,256,0,0,0,true};n.reject();}
    {Fixture n;n.c.tiles[0]=Context::Tile{0,dst+12,8,256,0,0,0,true};n.reject();}
    {Fixture n;n.set(0xc308,1021);n.set(0xc310,1021);n.set(0x6304,8192u<<16);n.reject();}
    {Fixture n;n.set(0xc308,1023u<<16);n.set(0xc310,1023u<<16);n.reject();}
    std::cout<<"Scaled image rows, updates, reservations, unknown modes and bounds passed\n";
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
