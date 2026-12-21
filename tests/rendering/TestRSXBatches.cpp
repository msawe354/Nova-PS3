#include "cpu/ppu/PPU.hpp"
#include "rsx/RSXContext.hpp"
#include <iostream>

using namespace nova;
using namespace nova::rsx;
namespace {
void check(bool ok,const char* what) { if(!ok) throw std::runtime_error(what); }
template<class F> void reject(F f,std::string_view expected) {
    try { f(); } catch(const std::exception& e) {
        if(std::string_view(e.what()).starts_with(expected)) return;
        throw;
    }
    throw std::runtime_error("accepted unsupported state");
}
struct Scene {
    static constexpr unsigned page=IoMap::page,verts=0x2000,indices=0x3000,fp=0x4000;
    Ppu p{3*page};
    std::shared_ptr<Context> c=std::make_shared<Context>();
    unsigned write=0x1000;
    Scene() {
        auto& map=p.sysutil.gcm;
        map.context=c;map.regions.push_back({0,0,page});
        p.vm.objects[0]={2*page,page,page,Context::local};p.vm.mappings[Context::local]=0;
        p.store(c->control()+4,write);
        c->flip_mode=1;c->buffers[0]={0,32,8,8};
    }
    void packet(std::initializer_list<unsigned> words) {
        for(auto w:words) {p.store(write,w);write+=4;}
        p.store(c->control(),write);
        service_display(p,1);
        check(p.load(c->control()+4)==write,"FIFO not consumed");
    }
    void index_tests() {
        auto& a=c->vertex_indices;
        packet({0x41808,5,0x41814,0xff000003,0x41814,0x01000103});
        check(a.size()==258 && a.front()==3 && a[255]==258 && a.back()==260,"batch lengths");
        packet({0x41810,888,0x4180c,0x01230045});
        check(a[258]==888 && a[259]==0x45 && a[260]==0x123,"element order");
        auto unchanged=a;
        auto append=[&](unsigned method,unsigned arg){surface_method(p,*c,method,arg);};
        reject([&]{append(0x1818,7);},"unsupported GCM mixed");
        // Second element is on an absent IO page. No partial append.
        append(0x181c,page-2);append(0x1820,0x11);
        reject([&]{append(0x1824,1u<<24);},"unmapped GCM index");
        check(a==unchanged,"partly applied index packet");
        append(0x181c,3);
        reject([&]{append(0x1824,0);},"invalid GCM index bounds");
        append(0x181c,0);append(0x1820,0x20);
        reject([&]{append(0x1824,0);},"unsupported GCM index format");
        append(0x1dac,1);append(0x1db0,0x123);
        reject([&]{append(0x180c,0x1230045);},"unsupported GCM primitive restart");
        a.resize(65535);
        reject([&]{append(0x1814,1u<<24);},"invalid GCM vertex count");
        check(a.size()==65535,"oversized batch changed stream");
    }
    void geometry() {
        // A single position MOV and a constant red fragment output.
        const unsigned src=(0x1b<<8)|2;
        packet({0x100b80,(1u<<30)|(63<<15),(1u<<22)|(src>>9),(src&511)<<23,(15u<<13)|1});
        const std::array<unsigned,8> code={(1u<<24)|(15u<<9)|1,(7u<<18)|(0xe4u<<9)|2,0,0,
                                           0x3f800000,0,0,0x3f800000};
        for(unsigned i=0;i<code.size();++i) p.store(Context::local+fp+4*i,std::rotl(code[i],16));
        packet({0x408e4,fp|1,0x41d60,0x40,0x140200,8u<<16,8u<<16,0x108,32,0,
                0x40220,1,0x40324,0x01010101,0x808c0,8u<<16,8u<<16,
                0x80a20,0x40800000,0x40800000,0xc0a30,0x40800000,0x40800000,0x3f800000,
                0x41680,verts|0x80000000u,0x41740,0x1042});
        const std::array<std::array<float,4>,4> xyz={{{0,0,0,1},{-1,-1,0,1},{3,-1,0,1},{-1,3,0,1}}};
        for(unsigned i=0;i<4;++i) for(unsigned j=0;j<4;++j)
            p.store(verts+i*16+4*j,std::bit_cast<unsigned>(xyz[i][j]));
    }
    void readback() {
        packet({0x41808,0,0x4e920,0});
        check(c->front==0 && c->scanout.size()==8*8*4,"guest flip missing");
        for(unsigned i=0;i<64;i++) {
            check(p.load(Context::local+i*4)==0xffff0000,"array draw lost or wrong indices");
            const auto* pix=c->scanout.data()+4*i;
            check(pix[0]==255 && pix[1]==255 && !pix[2] && !pix[3],"wrong guest scanout");
            p.store(Context::local+i*4,0); // A stale image must not pass the next draw.
        }
    }
    void draws() {
        geometry();
        // Split a triangle across packets; no packet contains a whole one.
        packet({0x41808,5,0x41814,1,0x41814,0x01000002});readback();
        packet({0x41808,5,0x41810,1,0x4180c,0x00030002});readback();
        // Nonzero first element, sentinel at element zero; big-endian U16 in main.
        p.store(indices,1);p.store(indices+4,0x00030002);
        packet({0x8181c,indices,0x11,0x41808,5,0x41824,0x02000001});readback();
        p.store(Context::local+indices,2);p.store(Context::local+indices+4,1);
        p.store(Context::local+indices+8,3);
        packet({0x8181c,indices,0,0x41808,5,0x41824,0x02000000});readback();
        // Same pipeline and full viewport, now with a non-origin 2x3
        // scissor. Untouched guest pixels cannot be reconstructed from GPU
        // history: another producer changed them since the previous draw.
        for(unsigned i=0;i<64;i++) p.store(Context::local+i*4,0xff113355+i);
        packet({0x808c0,(2u<<16)|3,(3u<<16)|4,0x41808,5,0x41814,0x02000001,0x41808,0,0x4e920,0});
        for(unsigned i=0;i<64;i++) {
            unsigned x=i%8,y=i/8;
            auto expect=x>=3 && x<5 && y>=4 && y<7?0xffff0000u:0xff113355+i;
            check(p.load(Context::local+i*4)==expect,"partial scissor corrupted guest color");
            p.store(Context::local+i*4,0);
        }
        packet({0x808c0,8u<<16,8u<<16});
        // Degenerate geometry is NOT a red rectangle.
        packet({0x41808,5,0x400c1810,1,1,1,0x41808,0,0x4e920,0});
        for(auto v:c->scanout) check(v==0,"stale or synthetic frame");
    }
};
}
int main(int argc,char**) try {
    Scene{}.index_tests();
    if(argc>1) Scene{}.draws();
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
