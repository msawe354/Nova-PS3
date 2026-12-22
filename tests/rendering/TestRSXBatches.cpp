#include "cpu/ppu/PPU.hpp"
#include "rsx/RSXContext.hpp"
#include "rsx/geometry/QuadElements.hpp"
#include "rsx/shaders/ShaderProgram.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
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
        for(auto mode:{8u,9u}) {
            QuadElements hi(mode,65536);
            check(hi.count()==(mode==8?98304u:196602u),"quad limit truncated output count");
            std::vector<uint16_t> elements(hi.count()+2,0x55aa);
            hi.write(reinterpret_cast<uint8_t*>(elements.data()+1));
            check(elements.front()==0x55aa && elements.back()==0x55aa &&
                  elements[hi.count()-(mode==9)]==65535,"quad limit wrapped or wrote out of range");
            reject([&]{QuadElements invalid(mode,65537);},"invalid GCM vertex count");
            const std::array<VertexRange,2> separated={{{1,4},{65532,4}}};
            QuadElements plan(mode,65536,separated);
            std::array<uint16_t,14> bounded;bounded.fill(0x55aa);
            plan.write(reinterpret_cast<uint8_t*>(bounded.data()+1));
            check(plan.count()==12 && bounded[1]==1 && bounded[7]==65532 &&
                  bounded[mode==9?9:12]==65535 && bounded.front()==0x55aa && bounded.back()==0x55aa,
                  "restarted quad index generation wrapped or overran the 16-bit limit");
        }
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
        append(0x180c,0x1230045);
        check(c->restart_positions==std::vector<uint32_t>{uint32_t(a.size()-1)},"triangle list restart not recorded");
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
    static constexpr unsigned zeta=0x5000,zpitch=40;
    uint32_t z(unsigned x,unsigned y) const {return Context::local+zeta+y*zpitch+4*x;}
    void depth_setup() {
        packet({0x80200,8u<<16,8u<<16,0x40208,0x148,0x40214,zeta,0x4022c,zpitch,0x40198,0xfeed0000,
                0x808c0,8u<<16,8u<<16});
    }
    void depth_clear() {
        depth_setup();
        for(unsigned y=0;y<8;++y) for(unsigned x=0;x<10;++x) p.store(z(x,y),0x112233a5);
        packet({0x808c0,(3u<<16)|2,(2u<<16)|1,0x41d8c,0xfedcba77,0x41d94,1});
        for(unsigned y=0;y<8;++y) for(unsigned x=0;x<10;++x) {
            auto want=x>=2 && x<5 && y>=1 && y<3?0xfedcbaa5u:0x112233a5u;
            check(p.load(z(x,y))==want,"depth-only clear changed stencil, padding or scissor extent");
        }
        packet({0x41d94,2});
        check(p.load(z(2,1))==0xfedcba77 && p.load(z(2,3))==0x112233a5,"stencil-only clear");
        auto bad=[&](unsigned reg,unsigned value,const char* error) {
            surface_method(p,*c,reg,value);
            reject([&]{surface_method(p,*c,0x1d94,3);},error);
            check(p.load(z(2,1))==0xfedcba77,"rejected clear changed guest memory");
        };
        bad(0x22c,12,"invalid GCM depth target");surface_method(p,*c,0x22c,zpitch);
        bad(0x198,0xfeed0001,"unsupported GCM depth format");
    }
    void zdraw(float depth,unsigned rgb) {
        for(unsigned i=1;i<4;++i) p.store(verts+16*i+8,std::bit_cast<unsigned>(depth));
        for(unsigned i=0;i<3;++i)
            p.store(Context::local+fp+16+4*i,((rgb>>(2-i))&1)?0x00003f80u:0u);
        packet({0x41808,5,0x41814,0x02000001,0x41808,0,0x4e920,0});
    }
    void depth_draw() {
        geometry();depth_setup();
        packet({0x41d8c,0xffffffab,0x41d94,3,0xc0a6c,0x201,1,1});
        zdraw(0.5f,4);
        const auto first=p.load(z(3,4));
        check(p.load(Context::local)==0xffff0000 && ((first>>8)==0x800000 || (first>>8)==0x7fffff) &&
              (first&255)==0xab,"depth pass did not write z or preserve stencil");
        zdraw(0.75f,2);
        check(p.load(Context::local)==0xffff0000 && p.load(z(3,4))==first,"farther triangle passed LESS");
        packet({0x40a70,0,0x808c0,(2u<<16)|3,(2u<<16)|4});
        zdraw(0.25f,2);
        check(p.load(Context::local)==0xffff0000 && p.load(Context::local+(4*8+3)*4)==0xff00ff00 &&
              p.load(z(3,4))==first,"read-only depth or non-origin scissor failed");
        packet({0x40a6c,0x204,0x40a70,1});
        zdraw(0.75f,1);
        check(p.load(Context::local+(4*8+3)*4)==0xff0000ff &&
              (p.load(z(3,4))>>8)>(first>>8) && (p.load(z(3,4))&255)==0xab &&
              p.load(z(2,4))==first,"GREATER, pipeline switch or scissored depth readback failed");
        const auto after=p.load(z(3,4));
        packet({0x40a74,0});
        zdraw(0.25f,4);
        check(p.load(Context::local+(4*8+3)*4)==0xffff0000 && p.load(z(3,4))==after,
              "depth write without depth test or stale depth pipeline");
    }
    void stencil_draw() {
        geometry();depth_setup();
        packet({0x41d8c,0xcccccca0,0x41d94,3,
                0x40328,1,0x4032c,0x0f,0xc0330,0x207,0xa5,0xff,0xc033c,0x1e00,0x1e00,0x1e01});
        zdraw(0.5f,4);
        check(p.load(Context::local)==0xffff0000 && p.load(z(3,4))==0xcccccca5,
              "masked stencil replacement or disabled depth test failed");
        packet({0x4032c,0,0xc0330,0x202,0xb5,0x0f});
        zdraw(0.75f,2);
        check(p.load(Context::local)==0xff00ff00 && p.load(z(3,4))==0xcccccca5,
              "compare mask or read-only stencil changed guest memory");
        packet({0x4032c,0x0f,0x40334,0x06,0x4033c,0x1e02});
        zdraw(0.25f,1);
        check(p.load(Context::local)==0xff00ff00 && p.load(z(3,4))==0xcccccca6,
              "stencil fail did not block color and apply increment");
        packet({0xc0a6c,0x201,1,1,0x40330,0x207,0x40340,0x150a});
        zdraw(0.875f,1);
        check(p.load(Context::local)==0xff00ff00 && p.load(z(3,4))==0xcccccca9,
              "depth fail did not trigger stencil operation or preserved color");
        // Odd-sized scissor makes the stencil transfer 6 bytes, while the
        // depth plane holds six independent four-byte values.
        packet({0x808c0,(3u<<16)|2,(2u<<16)|3,0x4032c,0xff,0x40334,0x70});
        zdraw(0.25f,1);
        auto inside=p.load(z(2,3));
        check(p.load(Context::local+(3*8+2)*4)==0xff0000ff &&
              ((inside>>8)==0x400000 || (inside>>8)==0x3fffff) && (inside&255)==0x70 &&
              p.load(z(1,3))==0xcccccca9 && p.load(Context::local)==0xff00ff00,
              "scissored color/depth/stencil readback failed");
    }
    void opposite_windings() {
        geometry();
        // With the positive Y viewport in geometry(), each left triangle
        // winds clockwise in framebuffer coordinates; the right half reverses.
        constexpr std::array<std::array<float,2>,12> xy{{
            {-1,-1},{0,-1},{-1,1}, {0,-1},{0,1},{-1,1},
            {0,-1},{0,1},{1,-1}, {1,-1},{0,1},{1,1}
        }};
        for(unsigned i=0;i<xy.size();++i) {
            for(unsigned k=0;k<2;++k) p.store(verts+16*i+4*k,std::bit_cast<unsigned>(xy[i][k]));
            p.store(verts+16*i+8,0);p.store(verts+16*i+12,0x3f800000);
        }
    }
    void two_sided_stencil() {
        opposite_windings();depth_setup();
        constexpr auto seed=0x123456a0u,background=0xff012345u,red=0xffff0000u;
        auto reset=[&] {
            for(unsigned y=0;y<8;++y) for(unsigned x=0;x<10;++x) {
                p.store(z(x,y),seed);
                if(x<8) p.store(Context::local+4*(8*y+x),background);
            }
        };
        auto draw=[&] {packet({0x41808,5,0x41814,0x0b000000,0x41808,0});};
        packet({0x40328,1,0x40348,1,
                0x4032c,0,0xc0330,0x200,0x08,0xff,0xc033c,0x1e00,0x1e00,0x1e00,
                0x4034c,0xf,0xc0350,0x207,0x0b,0xff,0xc035c,0x1e00,0x1e00,0x1e01});
        for(auto [winding,reference]:{std::pair{0x900u,0x0bu},std::pair{0x901u,0x0bu},
                                      std::pair{0x901u,0x0du}}) {
            reset();packet({0x41834,winding,0x40354,reference});draw();
            for(unsigned y=0;y<8;++y) for(unsigned x=0;x<10;++x) {
                const bool back=x<8 && ((x<4)!=(winding==0x900));
                check(p.load(z(x,y))==(seed|(back?reference:0)),
                      "two-sided stencil lost back-only writes or touched depth/padding");
                if(x<8) check(p.load(Context::local+4*(8*y+x))==(back?red:background),
                              "wrong stencil face for guest winding");
            }
        }
        // Reversing the guest viewport Y scale reverses the facing. Depth NEVER
        // forces distinct per-face ZFAIL operations without changing color or Z.
        reset();packet({0x41834,0x900,0x40a34,0xc0800000,0xc0a6c,0x200,1,1,
                        0x4032c,0x0f,0x40330,0x207,0x40340,0x1e02,
                        0x4034c,0xf0,0x40360,0x150a});draw();
        for(unsigned y=0;y<8;++y) for(unsigned x=0;x<10;++x) {
            const auto expected=x<4?0x12345650u:x<8?0x123456a1u:seed;
            check(p.load(z(x,y))==expected,"wrong two-sided depth-fail operation after viewport inversion");
            if(x<8) check(p.load(Context::local+4*(8*y+x))==background,"depth NEVER wrote color");
        }
        packet({0x40a74,0,0x40a34,0x40800000});
        // Single-sided mode must use the front state on both windings.
        reset();packet({0x40348,0,0x4032c,0xf0,0xc0330,0x207,0x70,0xff,0x40344,0x1e01});draw();
        for(unsigned y=0;y<8;++y) for(unsigned x=0;x<8;++x)
            check(p.load(z(x,y))==0x12345670 && p.load(Context::local+4*(8*y+x))==red,
                  "stale two-sided stencil after disabling back face state");
    }
    void cull_faces() {
        opposite_windings();depth_setup();
        constexpr unsigned bg=0xff013579,red=0xffff0000,initial=0x65432170;
        // All surviving fragments replace the low nibble of stencil.
        packet({0x40328,1,0x4032c,0x0f,0xc0330,0x207,6,0xff,0xc033c,0x1e00,0x1e00,0x1e01});
        auto run=[&](unsigned enabled,unsigned face,unsigned winding,bool reflect,unsigned visible) {
            for(unsigned y=0;y<8;++y) for(unsigned x=0;x<10;++x) {
                p.store(z(x,y),initial);
                if(x<8) p.store(Context::local+4*(8*y+x),bg);
            }
            packet({0x4183c,enabled,0x81830,face,winding,0x40a34,reflect?0xc0800000u:0x40800000u,
                    0x41808,5,0x41814,0x0b000000,0x41808,0});
            for(unsigned y=0;y<8;++y) for(unsigned x=0;x<10;++x) {
                const bool pass=x<8 && (visible&(x<4?1:2));
                if(x<8) check(p.load(Context::local+4*(8*y+x))==(pass?red:bg),"incorrect face culling color");
                check(p.load(z(x,y))==(pass?(initial|6):initial),"culled face wrote depth/stencil/padding");
            }
        };
        run(1,0x404,0x900,false,2);run(1,0x405,0x900,false,1);
        run(1,0x405,0x901,false,2);run(1,0x405,0x901,true,1);
        run(1,0x408,0x901,true,0);run(0,0x408,0x901,true,3);
        run(1,0x404,0x900,false,2); // return to an earlier pipeline
    }
    void blend_factors() {
        geometry();packet({0x40310,1,0x40320,0x80068006,0x808c0,4u<<16|2,3u<<16|1});
        auto run=[&](unsigned src_factor,unsigned dst_factor,unsigned constant,unsigned background,
                     unsigned source_alpha,unsigned expected) {
            for(unsigned i=0;i<4;++i) {
                const auto value=i==3?source_alpha/255.f:1.f;
                p.store(Context::local+fp+16+4*i,std::rotl(std::bit_cast<unsigned>(value),16));
            }
            for(unsigned i=0;i<64;++i) p.store(Context::local+4*i,background);
            // PSL1GHT emits both blend colors. COLOR2 does not supply ARGB8.
            packet({0x80314,src_factor,dst_factor,0x4031c,constant,0x4037c,0x1cde9f06,
                    0x41808,5,0x41814,0x02000001,0x41808,0});
            for(unsigned y=0;y<8;++y) for(unsigned x=0;x<8;++x)
                check(p.load(Context::local+4*(8*y+x))==(x>=2 && x<6 && y>=1 && y<4?expected:background),
                      "incorrect constant/destination/saturate blend factor");
        };
        constexpr unsigned bg=0x703050a8,c=0x2080bf39;
        run(0x80018001,0,c,bg,255,c);
        run(0x80018001,0,0xd040173f,bg,255,0xd040173f);
        run(0x80028002,0,c,bg,255,~c);
        run(0x80048003,0,c,bg,255,0xdf202020);
        run(0,0x80018001,c,0xffffffff,255,c);
        run(0x03060306,0,0,bg,255,bg);
        run(0x03070307,0,0,bg,255,~bg);
        run(0x03080308,0,0,0x60324468,0x40,0x40404040);
        run(0x03080308,0,0,0x60324468,0xc0,0xc09f9f9f);
        run(0x03080308,0,0,0xff324468,0xc0,0xc0000000);
    }
    void blend_equations() {
        geometry();
        constexpr unsigned background=0xa06040c0; // ARGB8
        constexpr unsigned component[]={224,64,32,96}; // RGBA8, fragment literal
        for(unsigned i=0;i<4;++i)
            p.store(Context::local+fp+16+i*4,std::rotl(std::bit_cast<unsigned>(component[i]/255.f),16));
        // Partial scissor: six of the 64 pixels should change.
        packet({0x808c0,(3u<<16)|2,(2u<<16)|3,0x40310,1});
        auto seed=[&] {for(unsigned i=0;i<64;++i) p.store(Context::local+i*4,background);};
        auto draw=[&](unsigned rgb,unsigned alpha,unsigned factors,unsigned inside) {
            seed();
            packet({0x80314,factors,factors,0x40320,(alpha<<16)|rgb,
                    0x41808,5,0x41814,0x02000001,0x41808,0,0x4e920,0});
            check(c->scanout.size()==8*8*4,"blend flip missing");
            for(unsigned i=0;i<64;++i) {
                const unsigned want=(i%8>=2 && i%8<5 && i/8>=3 && i/8<5)?inside:background;
                if(p.load(Context::local+4*i)!=want) {
                    std::cerr<<"blend RGB/alpha "<<std::hex<<rgb<<'/'<<alpha<<" expected "<<want
                             <<" got "<<p.load(Context::local+4*i)<<std::dec<<'\n';
                    throw std::runtime_error("wrong guest blend result");
                }
                for(unsigned k=0;k<4;++k)
                    check(c->scanout[4*i+k]==((want>>(24-k*8))&255),"wrong blend scanout");
            }
        };
        constexpr unsigned add=0x8006,min=0x8007,max=0x8008,sub=0x800a,rev=0x800b,one=0x10001;
        draw(add,add,one,0xffff80e0); // Normalized color and alpha saturate.
        draw(sub,rev,one,0x40800000);
        draw(rev,sub,one,0x000000a0);
        draw(min,max,0,0xa0604020);   // MIN/MAX ignore ZERO factors.
        draw(max,min,0,0x60e040c0);
        draw(sub,rev,one,0x40800000); // Revisit a cached pipeline.
        packet({0x40310,0});
        draw(0xffff,0xffff,0,0x60e04020); // Disabled blending ignores equation.
        seed();
        packet({0x40310,1,0x41808,5,0x41814,0x02000001});
        for(auto invalid:{(0xf006u<<16)|add,(add<<16)|0xf006u}) {
            surface_method(p,*c,0x320,invalid);
            reject([&]{surface_method(p,*c,0x1808,0);},"unsupported GCM blend equation");
            for(unsigned i=0;i<64;++i)
                check(p.load(Context::local+4*i)==background,"unsupported blend wrote guest color");
        }
    }
    void quad_draws() {
        geometry();
        // Add 64 red per covered pixel, so even a one-pixel overlap shows up.
        p.store(Context::local+fp+16,std::rotl(std::bit_cast<unsigned>(0.25f),16));
        packet({0x40310,1,0x80314,0x10001,0x10001,0x40320,0x80068006});
        auto set=[&](unsigned index,unsigned x,unsigned y) {
            const std::array value={float(x)/4-1,float(y)/4-1,0.f,1.f};
            for(unsigned k=0;k<4;++k) p.store(verts+index*16+4*k,std::bit_cast<unsigned>(value[k]));
        };
        auto verify=[&](auto inside) {
            for(unsigned y=0;y<8;++y) for(unsigned x=0;x<8;++x) {
                const unsigned want=inside(x,y)?0xff400000u:0;
                check(p.load(Context::local+4*(y*8+x))==want,"wrong quad coverage or double blend");
                p.store(Context::local+4*(y*8+x),0);
            }
        };
        set(0,1,1);set(1,4,1);set(2,4,3);set(3,1,3);
        set(4,5,4);set(5,7,4);set(6,7,7);set(7,5,7);
        set(8,0,0);set(9,8,0);set(10,0,8); // Incomplete trailing quad: no triangle.
        packet({0x41808,8,0x41814,0x02000000,0x41814,0x07000003,0x41808,0,0x4e920,0});
        verify([](unsigned x,unsigned y){return (x>=1 && x<4 && y>=1 && y<3) ||
                                                       (x>=5 && x<7 && y>=4 && y<7);});
        // Paired strip vertices are physically shuffled; guest indices select
        // the order (top-left, bottom-left), then two more pairs.
        set(3,1,2);set(1,1,6);set(5,4,2);set(2,4,6);set(6,7,2);set(4,7,6);set(7,8,8);
        packet({0x41808,9,0x4180c,0x00010003,0x4180c,0x00020005,0x4180c,0x00040006,
                0x41810,7,0x41808,0,0x4e920,0});
        verify([](unsigned x,unsigned y){return x>=1 && x<7 && y>=2 && y<6;});
        packet({0x41808,9,0x41814,0x02000000,0x41808,0,0x4e920,0});
        verify([](unsigned,unsigned){return false;});
    }
    void restart_decode() {
        packet({0x41808,6,0x41dac,1,0x41db0,0x123,0x41814,0x02000122,0x4180c,0x01230124,
                0x41dac,0,0x41810,0x123,0x41dac,1,0x41db0,0x22,0x41810,0x22,
                0x41db0,0xffff0123u,0x4180c,0x01230123});
        check(c->restart_positions==std::vector<uint32_t>{4,6},
              "DRAW_ARRAYS restarted, marker truncated, or old restart state reused");
        const auto saved=c->vertex_indices;
        p.store(page-4,0x00000123);
        packet({0x41db0,0x123,0x8181c,page-2,0x11});
        reject([&]{surface_method(p,*c,0x1824,0x01000000);},"unmapped GCM index array");
        check(c->vertex_indices==saved && c->restart_positions==std::vector<uint32_t>{4,6},
              "failed index fetch partially appended restart boundaries");
    }
    void restart_draws() {
        geometry();
        p.store(Context::local+fp+16,std::rotl(std::bit_cast<unsigned>(0.25f),16));
        packet({0x40310,1,0x80314,0x10001,0x10001,0x40320,0x80068006,0x41dac,1,0x4183c,1,0x81830,0x405,0x900});
        for(unsigned mode:{6u,7u}) {
            for(unsigned island=0;island<2;++island) {
                const unsigned left=island?5:0,top=island?4:1;
                for(unsigned n=0;n<4;++n) {
                    const unsigned x=left+3*(mode==6?(n&1):(n==1 || n==2));
                    const unsigned y=top+3*(n>=2);
                    const auto i=island*4+n;
                    p.store(verts+16*i,std::bit_cast<unsigned>(x/4.f-1));
                    p.store(verts+16*i+4,std::bit_cast<unsigned>(y/4.f-1));
                    p.store(verts+16*i+8,0);p.store(verts+16*i+12,0x3f800000);
                }
            }
            for(bool short_index:{false,true}) {
                for(unsigned i=0;i<64;++i) p.store(Context::local+i*4,0);
                const auto marker=short_index?0xfecau:0xfff12345u;
                packet({0x41db0,marker,0x41808,mode,0x41810,marker}); // Leading restart.
                // The first island has an odd number of indices, ending in a
                // degenerate. Back-face culling would expose leaked strip parity.
                const unsigned order[]={0,1,2,3,3,marker,marker,4,5,6,7,marker};
                if(short_index) {
                    for(unsigned i=0;i<12;i+=2) p.store(indices+2*i,(order[i]<<16)|order[i+1]);
                    packet({0x8181c,indices,0x11,0x41824,0x05000000,0x41824,0x05000006});
                } else {
                    for(auto v:order) packet({0x41810,v});
                }
                packet({0x41810,marker,0x41808,0});
                for(unsigned y=0;y<8;++y) for(unsigned x=0;x<8;++x) {
                    const bool visible=(x<3 && y>=1 && y<4) || (x>=5 && y>=4 && y<7);
                    check(p.load(Context::local+4*(8*y+x))==(visible?0xff400000u:0),
                          "primitive restart bridged islands, lost triangles or double blended");
                }
            }
        }
        // An all-restart or too-short stream does not fetch any vertex or
        // claim a draw-backed frame.
        c->draw_since_flip=false;
        packet({0x41db0,0xf1234567,0x41808,6,0x41810,0xf1234567,0x41810,0xeeeeeeee,
                0x41810,0xf1234567,0x41808,0});
        check(!c->draw_since_flip,"empty restarted strip reported a draw");
    }
    void restart_lists_and_quads() {
        geometry();p.store(Context::local+fp+16,std::rotl(std::bit_cast<unsigned>(0.25f),16));
        packet({0x40310,1,0x80314,0x10001,0x10001,0x40320,0x80068006,0x41dac,1,0x41db0,0xffffffff});
        for(unsigned i=0;i<8;++i) {
            const unsigned x=(i<4?1:5)+2*(i&1),y=1+5*((i>>1)&1);
            p.store(verts+16*i,std::bit_cast<unsigned>(x/4.f-1));
            p.store(verts+16*i+4,std::bit_cast<unsigned>(y/4.f-1));
            p.store(verts+16*i+8,0);p.store(verts+16*i+12,0x3f800000);
        }
        for(unsigned mode:{5u,8u,9u}) {
            for(unsigned i=0;i<64;++i) p.store(Context::local+4*i,0);
            packet({0x41808,mode,0x41810,0xffffffff});
            for(unsigned start:{0u,4u}) {
                if(mode==5) for(unsigned n:{0u,1u,2u,1u,3u,2u}) packet({0x41810,start+n});
                if(mode==8) for(unsigned n:{0u,1u,3u,2u}) packet({0x41810,start+n});
                if(mode==9) for(unsigned n:{0u,2u,1u,3u}) packet({0x41810,start+n});
                // Incomplete primitive tail; must not be fetched or carried
                // across the next restart. Not the sentinel.
                packet({0x41810,0xeeeeeeee,0x41810,0xffffffff});
            }
            packet({0x41808,0});
            for(unsigned y=0;y<8;++y) for(unsigned x=0;x<8;++x) {
                const bool inside=(x==1 || x==2 || x==5 || x==6) && y>=1 && y<6;
                check(p.load(Context::local+4*(8*y+x))==(inside?0xff400000u:0),
                      "restarted triangle list or quad groups crossed boundaries");
            }
        }
    }
    void shader_vector_math() {
        geometry();
        using Quad=VertexProgram::Quad;
        constexpr unsigned id=0xe4<<9,always=7<<18,dst=15<<9;
        const auto literal=[](std::array<float,4> v){return std::bit_cast<Quad>(v);};
        auto program=[&](std::initializer_list<Quad> code) {
            unsigned addr=Context::local+fp;
            for(auto q:code) for(auto n:q) {p.store(addr,std::rotl(n,16));addr+=4;}
        };
        auto verify=[&](unsigned color) {
            for(unsigned i=0;i<64;++i) p.store(Context::local+4*i,0x43218765);
            packet({0x41808,5,0x41814,0x02000001,0x41808,0,0x4e920,0});
            for(unsigned i=0;i<64;++i) check(p.load(Context::local+4*i)==color,"incorrect RSX vector math");
        };
        const Quad mov_to_r1{(1u<<24)|dst|2,always|id|2,0,0};
        auto fragment=[&](unsigned op,Quad a,Quad b,unsigned color) {
            program({mov_to_r1,a,Quad{(op<<24)|dst|1,always|id|4,id|2,0},b});
            verify(color);
        };
        const auto a=literal({0.5f,0.25f,0.75f,4.f});
        const auto b=literal({0.5f,0.5f,0.5f,0.125f});
        auto poison=b;poison[3]=0x7fc00000u;
        fragment(5,a,poison,0xbfbfbfbf); // DP3 = 0.75 independent of source W.
        fragment(7,a,b,0x20ff20bf);       // DST = (1, a.y*b.y, a.z, b.w).
        auto unused_a=a,unused_b=b;
        unused_a[0]=unused_a[3]=unused_b[0]=unused_b[2]=0x7fc00000u;
        fragment(7,unused_a,unused_b,0x20ff20bf);
        fragment(6,a,b,0xffffffff);       // DP4 includes the real W (clamps).
        struct Rel {unsigned fp,vp,want;};
        // Source component relations: equal, less, greater, greater.
        constexpr Rel relations[]={{10,11,0x0000ff00},{11,12,0xffff00ff},{12,19,0x00ffff00},
                                   {13,18,0xff0000ff},{14,20,0xff00ffff},{15,16,0x00ff0000}};
        for(auto rel:relations) fragment(rel.fp,a,b,rel.want);
        auto nan_a=a,nan_b=b;nan_a[0]=nan_b[1]=0x7fc00000u;
        fragment(14,nan_a,nan_b,0xffffffff); // FP SNE is unordered-not-equal.
        fragment(11,nan_a,nan_b,0xff0000ff); // Ordered FP comparison with two NaN lanes.
        fragment(15,literal({0.f,-0.f,1.f,2.f}),literal({-0.f,0.f,1.f,3.f}),0x00ffffff);
        // Guest VP reads one constant and one constant-stride attribute;
        // output o[1] goes through the interpolator to a MOV fragment shader.
        constexpr unsigned v0=(0x1b<<8)|2,v1=(0x1b<<8)|3;
        program({Quad{(1u<<24)|(1u<<13)|dst|1,always|id|1,0,0}});
        for(unsigned i=0;i<4;++i) p.store(verts+0x400+4*i,a[i]);
        packet({0x41684,(verts+0x400)|0x80000000u,0x41744,0x42,0x41efc,0,0x101f00,b[0],b[1],b[2],b[3]});
        auto vertex=[&](unsigned op,unsigned color) {
            packet({0x41e9c,0,0x200b80,(1u<<30)|(63<<15),(1u<<22)|(v0>>9),(v0&511)<<23,(15u<<13),
                    (1u<<30)|(63<<15),(op<<22)|(1u<<8)|(v0>>9),((v0&511)<<23)|(v1<<6),(15u<<13)|5});
            verify(color);
        };
        vertex(6,0xdfdfdfdf); // DPH = dot(a.xyz,b.xyz) + b.w = 0.875.
        vertex(8,0x20ff20bf);
        vertex(7,0xffffffff);
        for(auto rel:relations) vertex(rel.vp,rel.want);
        // VP comparisons propagate unordered inputs. The fragment SNE(color,color)
        // then observes that NaN instead of relying on NaN-to-UNORM conversion.
        for(unsigned i=0;i<4;++i) p.store(verts+0x400+4*i,nan_a[i]);
        packet({0x41efc,0,0x101f00,nan_b[0],nan_b[1],nan_b[2],nan_b[3]});
        program({Quad{(14u<<24)|(1u<<13)|dst|1,always|id|1,id|1,0}});
        for(auto rel:relations) vertex(rel.vp,0x00ffff00);
    }
    void scalar_math() {
        // This suite uploads enough guest instructions to cross the fixture's
        // low vertex array; keep its advancing FIFO in a disjoint region.
        write=0x10000;p.store(c->control()+4,write);
        geometry();
        constexpr unsigned mov=1u<<22,va=(0x1bu<<8)|2,k=(0x1bu<<8)|3;
        constexpr unsigned r37=(0x1bu<<8)|(37u<<2)|1,all=15u<<13;
        auto vp=[&](Quad q){packet({0x100b80,q[0],q[1],q[2],q[3]});};
        const Quad position={(1u<<30)|(63u<<15),mov|(va>>9),(va&511)<<23,all};
        auto scalar=[&](unsigned src,unsigned cn,unsigned dest,unsigned temp,unsigned mask,bool end,unsigned op=2) {
            return Quad{63u<<15,(op<<27)|(cn<<12),src>>11,((src&2047)<<21)|(mask<<17)|(temp<<7)|(dest<<2)|unsigned(end)};
        };
        auto constants=[&](Quad a,Quad b) {
            packet({0x41efc,0,0x201f00,a[0],a[1],a[2],a[3],b[0],b[1],b[2],b[3]});
        };
        auto verify=[&](unsigned expected) {
            for(unsigned i=0;i<64;++i) p.store(Context::local+i*4,0x43218765);
            packet({0x41808,5,0x41814,0x02000001,0x41808,0});
            for(unsigned i=0;i<64;++i) if(auto pix=p.load(Context::local+i*4);pix!=expected)
                throw std::runtime_error("incorrect vertex scalar math at pixel "+std::to_string(i)+
                    " (expected "+std::to_string(expected)+", got "+std::to_string(pix)+")");
        };
        const Quad frag={(1u<<24)|(1u<<13)|(15u<<9)|1,(7u<<18)|(0xe4u<<9)|1u,0,0};
        for(unsigned i=0;i<4;++i) p.store(Context::local+fp+4*i,std::rotl(frag[i],16));
        // RCP(8)=1/8, whose UNORM8 result is unambiguously 32. An exact
        // 1/2 may produce either 127 or 128; test that value in the VP below.
        constants({0,0x41000000,0x40800000,0x40000000},{0x3f800000,0,0,0x3f800000});
        const unsigned yyyy=(0x55u<<8)|3,zzzz=(0xaau<<8)|3;
        packet({0x41e9c,0});vp(position);vp(scalar(yyyy,0,1,63,15,true));verify(0x20202020);
        packet({0x41e9c,0});vp(position);
        vp({(1u<<30)|(63u<<15),mov|(1u<<12)|(k>>9),(k&511)<<23,all|4});
        vp(scalar(yyyy,0,1,63,5,true));verify(0x20ff2000); // Only G/W overwritten.
        packet({0x41e9c,0});vp(position);vp(scalar(zzzz,0,31,37,15,false));
        vp({(1u<<30)|(63u<<15),mov|(r37>>9),(r37&511)<<23,all|5});verify(0x40404040);
        // Keep the exact RCP(2)=0.5 regression without quantizing 0.5 itself.
        constexpr unsigned wwww=(0xffu<<8)|3,half=0x3f000000;
        constants({0,0x41000000,0x40800000,0x40000000},{half,half,half,half});
        packet({0x41e9c,0});vp(position);vp(scalar(wwww,0,31,37,15,false));
        vp({(1u<<30)|(63u<<15),(16u<<22)|(1u<<12)|(r37>>9),((r37&511)<<23)|(k<<6),all|5});
        verify(0xffffffff); // SEQ r37, c1, replicated to all four channels.
        // Classify inside the VP so infinity and signed zero are not lost by interpolation.
        auto sign=[&](unsigned bits,unsigned count,unsigned want) {
            constants({bits,0,0,0},{0,0,0,0});packet({0x41e9c,0});vp(position);
            vp(scalar(3,0,31,37,15,false));
            for(unsigned i=1;i<count;++i) vp(scalar((37u<<2)|1,0,31,37,15,false));
            vp({(1u<<30)|(63u<<15),(11u<<22)|(1u<<12)|(r37>>9),((r37&511)<<23)|(k<<6),all|5});
            verify(want); // SLT r37, zero
        };
        sign(0x80000000,1,0xffffffff);sign(0,1,0);
        sign(0xff800000,2,0xffffffff);sign(0x7f800000,2,0);
        // RCC compares in the VP against exact IEEE bit-pattern limits from
        // NV_vertex_program1_1; UNORM conversion alone cannot see these bounds.
        for(auto [input,expected]:{std::pair{0u,0x5f800000u},std::pair{0x7f800000u,0x1f800000u},
             std::pair{0x1f000000u,0x5f800000u},std::pair{0x60000000u,0x1f800000u},
             std::pair{0x1f800000u,0x5f800000u},std::pair{0x5f800000u,0x1f800000u},
             std::pair{0x20000000u,0x5f000000u},std::pair{0x5f000000u,0x20000000u},
             std::pair{0x40800000u,0x3e800000u}}) for(unsigned sign:{0u,0x80000000u}) {
            const auto want=expected|sign;
            constants({input|sign,0,0,0},{want,want,want,want});
            packet({0x41e9c,0});vp(position);vp(scalar(3,0,31,37,15,false,3));
            vp({(1u<<30)|(63u<<15),(16u<<22)|(1u<<12)|(r37>>9),((r37&511)<<23)|(k<<6),all|5});
            verify(0xffffffff);
        }
        // EX2 and LG2: compare before interpolation/UNORM, including where the
        // result is outside [0,1]. Input comes from the y lane of guest c0.
        auto classify=[&](unsigned scalar_op,unsigned input,unsigned relation,float bound) {
            const auto bits=std::bit_cast<unsigned>(bound);
            constants({0x42c80000,input,0x7fc00000,0},{bits,bits,bits,bits});
            packet({0x41e9c,0});vp(position);vp(scalar(yyyy,0,31,37,15,false,scalar_op));
            vp({(1u<<30)|(63u<<15),(relation<<22)|(1u<<12)|(r37>>9),((r37&511)<<23)|(k<<6),all|5});
            verify(0xffffffff);
        };
        classify(14,0,16,1);classify(14,0x80000000,16,1);
        classify(14,0x7f800000,16,std::bit_cast<float>(0x7f800000u));
        classify(14,0xff800000,16,0);
        classify(13,0,16,std::bit_cast<float>(0xff800000u));
        classify(13,0x80000000,16,std::bit_cast<float>(0xff800000u));
        classify(13,0x7f800000,16,std::bit_cast<float>(0x7f800000u));
        classify(4,0,16,std::bit_cast<float>(0x7f800000u));
        classify(4,0x80000000,16,std::bit_cast<float>(0xff800000u));
        classify(4,0x7f800000,16,0);
        // Finite approximate results: two-sided intervals, never tie pixels.
        auto interval=[&](unsigned op,float input,float lo,float hi) {
            classify(op,std::bit_cast<unsigned>(input),18,lo);
            classify(op,std::bit_cast<unsigned>(input),11,hi);
        };
        interval(4,2.f,.70710f,.70712f);interval(4,25.f,.19999f,.20001f);
        interval(14,.5f,1.41420f,1.41423f);interval(14,-2.5f,.17677f,.17679f);
        interval(13,3.f,1.58495f,1.58498f);interval(13,.375f,-1.41505f,-1.41502f);
        // FP unordered-not-equal observes the VP NaN before UNORM conversion.
        const Quad neq={(14u<<24)|(1u<<13)|(15u<<9)|1,(7u<<18)|(0xe4u<<9)|1u,(0xe4u<<9)|1u,0};
        for(unsigned i=0;i<4;++i) p.store(Context::local+fp+4*i,std::rotl(neq[i],16));
        constants({0x7fc00001,0,0,0},{0,0,0,0});packet({0x41e9c,0});vp(position);
        vp(scalar(3,0,1,63,15,true));verify(0xffffffff);
        packet({0x41e9c,0});vp(position);vp(scalar(3,0,1,63,15,true,3));verify(0xffffffff);
        for(auto [op,input]:{std::pair{14u,0x7fc00001u},std::pair{13u,0x7fc00001u},
                             std::pair{13u,0xc0000000u},std::pair{13u,0xff800000u},
                             std::pair{4u,0x7fc00001u},std::pair{4u,0xc0000000u},std::pair{4u,0xff800000u}}) {
            constants({input,0,0,0},{0,0,0,0});packet({0x41e9c,0});vp(position);
            vp(scalar(3,0,1,63,15,true,op));verify(0xffffffff);
        }
        for(unsigned i=0;i<4;++i) p.store(Context::local+fp+4*i,std::rotl(frag[i],16));
        constants({0x3f800000,0,0x3f800000,0x41000000},{0,0,0,0});
        const unsigned constant_w=(0xffu<<8)|3,r7=(0x1bu<<8)|(7u<<2)|1;
        // MOV .xyz and RCP .w: shared result or temp, disjoint component masks.
        auto pair=[&](bool output,unsigned mask,unsigned ss,unsigned st) {
            const unsigned vt=output?63:7,dst=output?1:31;
            return Quad{(unsigned(output)<<30)|(vt<<15),(2u<<27)|mov|(k>>9),
                        ((k&511)<<23)|(ss>>11),((ss&2047)<<21)|(mask<<17)|
                        (14u<<13)|(st<<7)|(dst<<2)|unsigned(output)};
        };
        packet({0x41e9c,0});vp(position);vp(pair(true,1,constant_w,63));verify(0x20ff00ff);
        packet({0x41e9c,0});vp(position);vp(pair(false,1,constant_w,7));
        vp({(1u<<30)|(63u<<15),mov|(r7>>9),(r7&511)<<23,all|5});verify(0x20ff00ff);
        // Reversed routing: scalar result.w with vector RGB to r7; the next
        // vector MOV copies the latter into the same varying without losing W.
        packet({0x41e9c,0});vp(position);
        auto reversed=pair(false,1,constant_w,63);
        reversed[3]=(reversed[3]&~(31u<<2))|4;vp(reversed);
        vp({(1u<<30)|(63u<<15),mov|(r7>>9),(r7&511)<<23,(14u<<13)|5});verify(0x20ff00ff);
        // Overlapping writes and cross-slot read/write ordering are not inferred.
        packet({0x41e9c,0});vp(position);vp(pair(true,3,constant_w,63));
        reject([&]{(void)shaders_for_draw(p,*c);},"unsupported GCM paired vertex write conflict");
        packet({0x41e9c,0});vp(position);auto clash=pair(false,3,constant_w,7);clash[3]|=1;vp(clash);
        reject([&]{(void)shaders_for_draw(p,*c);},"unsupported GCM paired vertex write conflict");
        packet({0x41e9c,0});vp(position);vp({7u<<15,mov|(k>>9),(k&511)<<23,all|(31u<<2)});
        auto hazard=pair(false,15,r7,8);hazard[3]|=1;vp(hazard);
        reject([&]{(void)shaders_for_draw(p,*c);},"unsupported GCM paired vertex register dependency");
    }
    void shader_reuse() {
        geometry();
        const auto draw=[&]{packet({0x41808,5,0x41814,0x02000001,0x41808,0});};
        const auto all=[&](unsigned color) {
            for(unsigned i=0;i<64;++i) check(p.load(Context::local+i*4)==color,"stale cached shader output");
        };
        draw();draw();all(0xffff0000);
        check(c->shader_translations==1 && c->shader_cache_hits==1,"unchanged shaders rebuilt");
        p.store(Context::local+fp+16,0);p.store(Context::local+fp+20,0x00003f80u);
        draw();all(0xff00ff00);
        check(c->shader_translations==2 && c->vertex_translations==1 && c->fragment_translations==2,
              "embedded FP constant was not reread or rebuilt the unchanged VP");
        // VP position from attribute zero, color from guest constant zero.
        constexpr unsigned v=(0x1b<<8)|2,k=(0x1b<<8)|3;
        constexpr unsigned write_output=(1u<<30)|(63<<15),mov=1u<<22,mask=15u<<13;
        const std::array<uint32_t,4> fp_color={(1u<<24)|(1u<<13)|(15u<<9)|1,(7u<<18)|(0xe4u<<9)|1,0,0};
        for(unsigned i=0;i<4;++i) p.store(Context::local+fp+4*i,std::rotl(fp_color[i],16));
        packet({0x41e9c,0,0x200b80,write_output,mov|(v>>9),(v&511)<<23,mask,
                write_output,mov|(k>>9),(k&511)<<23,mask|5,0x41efc,0,0x101f00,0x3f800000,0,0,0x3f800000});
        draw();all(0xffff0000);
        packet({0x41efc,0,0x101f00,0,0,0x3f800000,0x3f800000});draw();all(0xff0000ff);
        check(c->shader_translations==4 && c->vertex_translations==3 && c->fragment_translations==3,
              "guest VP constants reused stale SPIR-V or rebuilt an unchanged FP");
        // Incomplete upload must not invalidate the committed instruction.
        packet({0x41e9c,1,0xc0b80,write_output,mov,3u<<23});draw();all(0xff0000ff);
        check(c->shader_cache_hits==2,"partial VP instruction invalidated committed shader");
        packet({0x40b8c,mask|5});draw();all(0);
        check(c->shader_translations==5,"completed VP rewrite kept a stale shader");
        // Only the low bits of the pixel reference change, not shader semantics.
        packet({0xc0304,1,0x206,0});draw();all(0);
        packet({0x4030c,1});draw();all(0);
        check(c->shader_translations==6 && c->shader_cache_hits==3,"alpha state cache mismatch");
        packet({0x40a30,std::bit_cast<uint32_t>(2.f)});draw();
        check(c->shader_translations==7,"viewport transform omitted from shader cache key");
        packet({0x408e4,page|2,0x41808,5,0x41814,0x02000001});
        reject([&]{surface_method(p,*c,0x1808,0);},"unmapped GCM fragment address");
        check(c->shader_cache_hits==3,"invalid guest fragment mapping hit shader cache");
        // A new FP requiring an unwritten varying cannot borrow a valid VS/FP
        // pair or replace it on a failed link.
        surface_method(p,*c,0x8e4,fp|1);
        p.store(Context::local+fp,std::rotl((1u<<24)|(2u<<13)|(15u<<9)|1,16));
        reject([&]{(void)shaders_for_draw(p,*c);},"invalid GCM missing shader varying");
        p.store(Context::local+fp,std::rotl(fp_color[0],16));
        (void)shaders_for_draw(p,*c);
        check(c->shader_translations==7 && c->shader_cache_hits==4,
              "failed stage-interface validation published a partial cache");
    }
    void shader_benchmark() {
        geometry();
        constexpr unsigned id=0xe4<<9,always=7<<18;
        for(unsigned extra:{0u,24u}) {
            if(extra) {
                // Extend the one-literal MOV with 24 MADs of its register.
                p.store(Context::local+fp,std::rotl((1u<<24)|(15u<<9),16));
                for(unsigned n=0;n<extra;++n) {
                    const std::array q={(4u<<24)|(15u<<9)|unsigned(n+1==extra),always|id,id,id};
                    for(unsigned i=0;i<4;++i) p.store(Context::local+fp+32+n*16+4*i,std::rotl(q[i],16));
                }
            }
            for(unsigned changing:{0u,1u,2u}) {
                constexpr unsigned iterations=2000;
                unsigned checksum=0;
                auto time=[&](bool cache) {
                    const auto start=std::chrono::steady_clock::now();
                    for(unsigned i=0;i<iterations;++i) {
                        if(changing) p.store(Context::local+fp+16,i%2?0x00003f80u:0u);
                        if(changing==2) c->registers[0xa30/4]=std::bit_cast<uint32_t>(i%2?4.f:3.f);
                        if(cache) checksum+=unsigned(shaders_for_draw(p,*c).fragment.words.size());
                        else checksum+=unsigned(translate(*c,fragment_code(p,*c)).fragment.words.size());
                    }
                    return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
                };
                std::array<double,11> plain,cache;
                for(unsigned pair=0;pair<12;++pair) {
                    if(pair%2) {double a=time(true),b=time(false);cache[pair-1]=a;plain[pair-1]=b;}
                    else {double a=time(false),b=time(true);if(pair){plain[pair-1]=a;cache[pair-1]=b;}}
                }
                auto fresh=translate(*c,fragment_code(p,*c));
                const auto& cached=shaders_for_draw(p,*c);
                check(fresh.vertex.words==cached.vertex.words && fresh.fragment.words==cached.fragment.words &&
                      checksum,"benchmark returned different SPIR-V");
                std::sort(plain.begin(),plain.end());std::sort(cache.begin(),cache.end());
                std::cout<<"synthetic_shader_lookup FP_instructions="<<extra+1<<" changing="<<changing
                         <<" draws="<<iterations<<" paired_samples=11 direct_median_ms="<<plain[5]
                         <<" memo_median_ms="<<cache[5]<<'\n';
            }
        }
    }
    void scaled_array_values() {
        constexpr unsigned base=0x10000;
        packet({0x41680,0x80000000u|base,0x41740,0x215});
        for(unsigned k=0;k<65536;k+=2) p.store(base+2*k,(k<<16)|(k+1));
        for(unsigned k=0;k<65536;++k) {
            const int integer=k<32768?int(k):int(k)-65536;
            check(vertex_attribute(p,*c,0,k)==std::array<float,4>{float(integer),0,0,1},
                  "S32K changed a signed 16-bit value or missing component");
        }
        packet({0x41740,0x447});
        for(unsigned k=0;k<256;k+=4) p.store(base+k,(k<<24)|((k+1)<<16)|((k+2)<<8)|(k+3));
        for(unsigned i=0;i<64;++i) {
            const unsigned k=4*i;
            check(vertex_attribute(p,*c,0,i)==std::array<float,4>{float(k),float(k+1),float(k+2),float(k+3)},
                  "UB256 normalized raw byte lanes");
        }
        packet({0x41740,0x37}); // Only the four-lane UB256 encoding is implemented.
        reject([&]{(void)vertex_attribute(p,*c,0,0);},"unsupported GCM vertex format");
        packet({0x41680,0x80000000u|(page-2),0x41740,0x35});
        p.store(page-4,0xdeada6f4);p.store(2*page,0x7fff8000);
        reject([&]{(void)vertex_attribute(p,*c,0,0);},"unmapped GCM vertex byte");
        p.sysutil.gcm.regions.push_back({2*page,page,page});
        check(vertex_attribute(p,*c,0,0)==std::array<float,4>{-22796,32767,-32768,1},
              "split mapped S32K crossed into the wrong physical page");
    }
    void scaled_array_draw() {
        geometry();
        constexpr unsigned v=(0x1b<<8)|2,k=(0x1b<<8)|3,output=(1u<<30)|(63<<15),mask=15u<<13;
        // MOV position; SEQ R,G,B,A against a guest constant before interpolation.
        packet({0x41e9c,0,0x200b80,output,(1u<<22)|(v>>9),(v&511)<<23,mask,
                output,(16u<<22)|(1u<<8)|(v>>9),((v&511)<<23)|(k<<6),mask|5});
        const Quad pass={(1u<<24)|(1u<<13)|(15u<<9)|1,(7u<<18)|(0xe4u<<9)|1,0,0};
        for(unsigned i=0;i<4;++i) p.store(Context::local+fp+4*i,std::rotl(pass[i],16));
        constexpr unsigned pos=0x9000,col=0x8200;
        for(unsigned i=0;i<3;++i) p.store(pos+6*i,((i==1?3u:0xffffu)<<16)|(i==2?3u:0xffffu));
        packet({0x81680,pos|0x80000000u,col,0x81740,0x625,0x47});
        auto constant=[&](std::array<float,4> value) {
            const auto bits=std::bit_cast<Quad>(value);
            packet({0x41efc,0,0x101f00,bits[0],bits[1],bits[2],bits[3]});
        };
        auto verify=[&](unsigned color) {
            for(unsigned i=0;i<64;++i) p.store(Context::local+4*i,0x12345678);
            packet({0x41808,5,0x41814,0x02000000,0x41808,0});
            for(unsigned i=0;i<64;++i) check(p.load(Context::local+4*i)==color,"incorrect GPU S32K/UB256");
        };
        constant({4,17,128,255});p.store(Context::local+col,0x041180ff);verify(0xffffffff);
        p.store(Context::local+col,0x041080ff);verify(0xffff00ff);
        packet({0x41744,0x45});constant({-32768,123,-1,32767});
        p.store(Context::local+col,0x8000007b);p.store(Context::local+col+4,0xffff7fff);verify(0xffffffff);
        p.store(Context::local+col+4,0x00017fff);verify(0xffffff00);
    }
    void half_array_values() {
        // Numeric oracle: evaluate sign, significand and exponent with ldexp;
        // no bit-level float widening algorithm is shared with the decoder.
        packet({0x41680,0x80010000u,0x41740,0x213});
        for(unsigned k=0;k<65536;k+=2) p.store(0x10000+2*k,(k<<16)|(k+1));
        for(unsigned k=0;k<65536;++k) {
            const auto v=vertex_attribute(p,*c,0,k);
            const unsigned e=(k>>10)&31,f=k&1023;
            const bool negative=(k>>15)!=0;
            check(v[1]==0 && v[2]==0 && v[3]==1,"missing binary16 attribute components");
            if(e==31 && f) {
                check(std::isnan(v[0]) && std::signbit(v[0])==negative,"binary16 NaN class/sign lost");continue;
            }
            float want=e==31?std::numeric_limits<float>::infinity():
                (e?std::ldexp(float(1024+f),int(e)-25):std::ldexp(float(f),-24));
            if(negative) want=-want;
            check(std::bit_cast<uint32_t>(v[0])==std::bit_cast<uint32_t>(want),"binary16 widening mismatch");
        }
    }
    void half_split_mapping() {
        packet({0x41680,0x80000000u|(page-2),0x41740,0x33});
        p.store(page-4,0xdead3800);p.store(2*page,0x3e00c000);
        reject([&]{(void)vertex_attribute(p,*c,0,0);},"unmapped GCM vertex byte");
        p.sysutil.gcm.regions.push_back({2*page,page,page});
        check(vertex_attribute(p,*c,0,0)==std::array<float,4>{0.5f,1.5f,-2.f,1.f},
              "binary16 array crossed into the wrong mapped page");
        c->inline_words={0x38003e00,0xc0000000};
        reject([&]{decode_inline(*c);},"unsupported GCM inline attribute format");
    }
    void half_array_draw() {
        geometry();
        constexpr unsigned v=(0x1b<<8)|2,output=(1u<<30)|(63<<15),mov=1u<<22,mask=15u<<13;
        packet({0x41e9c,0,0x200b80,output,mov|(v>>9),(v&511)<<23,mask,
                output,mov|(1u<<8)|(v>>9),(v&511)<<23,mask|5});
        const std::array<uint32_t,4> pass={(1u<<24)|(1u<<13)|(15u<<9)|1,(7u<<18)|(0xe4u<<9)|1,0,0};
        for(unsigned i=0;i<4;i++) p.store(Context::local+fp+4*i,std::rotl(pass[i],16));
        // Half XY / two bytes guest padding. Z and W must default to 0 and 1.
        constexpr unsigned pos=0x9000,pos32=0x9100,col=0x8200,col32=0x8240;
        for(unsigned i=0;i<3;++i) {
            uint16_t x=i==1?0x4200:0xbc00,y=i==2?0x4200:0xbc00;
            p.store(pos+6*i,(unsigned(x)<<16)|y);
            p.store(pos32+8*i,std::bit_cast<unsigned>(i==1?3.f:-1.f));
            p.store(pos32+8*i+4,std::bit_cast<unsigned>(i==2?3.f:-1.f));
        }
        auto color16=[&](unsigned r,unsigned g,unsigned b) {
            p.store(Context::local+col,(r<<16)|g);
            p.store(Context::local+col+4,(b<<16)|0xdeadu);
        };
        auto draw=[&](bool half) {
            std::array<uint32_t,64> result;
            for(unsigned i=0;i<64;++i) p.store(Context::local+4*i,0x12345a78);
            packet({0x81680,(half?pos:pos32)|0x80000000u,half?col:col32,
                    0x81740,half?0x623u:0x822u,half?0x33u:0x32u,
                    0x41808,5,0x41814,0x02000000,0x41808,0,0x4e920,0});
            for(unsigned i=0;i<64;++i) result[i]=p.load(Context::local+4*i);
            return result;
        };
        color16(0x3400,0x3600,0x3c00); // (1/4,3/8,1), no halfway channel.
        for(auto pixel:draw(true)) check(pixel==0xff4060ff,"wrong F16 non-tie color or geometry");
        color16(0,0x3c00,0); // Exact normalized endpoints, not a tolerance check.
        for(auto pixel:draw(true)) check(pixel==0xff00ff00,"wrong F16 endpoint color or geometry");
        color16(0x3400,0x3800,0x3c00);
        p.store(Context::local+col32,0x3e800000);p.store(Context::local+col32+4,0x3f000000);
        p.store(Context::local+col32+8,0x3f800000);
        const auto from_half=draw(true),from_float=draw(false);
        for(unsigned i=0;i<64;++i)
            check(from_half[i]==from_float[i] && (from_half[i]==0xff407fff || from_half[i]==0xff4080ff),
                  "F16/F32 tie paths differ or pixel is not one of the two exact ARGB words");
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
int main(int argc,char** argv) try {
    if(argc==2 && std::string_view(argv[1])=="--bench-shader-cache") {Scene{}.shader_benchmark();return 0;}
    Scene{}.index_tests();
    Scene{}.restart_decode();
    Scene{}.depth_clear();
    Scene{}.half_array_values();
    Scene{}.scaled_array_values();
    Scene{}.half_split_mapping();
    if(argc>1) {
        Scene{}.draws();
        Scene{}.depth_draw();
        Scene{}.stencil_draw();
        Scene{}.two_sided_stencil();
        Scene{}.cull_faces();
        Scene{}.blend_equations();
        Scene{}.blend_factors();
        Scene{}.quad_draws();
        Scene{}.restart_draws();
        Scene{}.restart_lists_and_quads();
        Scene{}.shader_vector_math();
        Scene{}.scalar_math();
        Scene{}.shader_reuse();
        Scene{}.half_array_draw();
        Scene{}.scaled_array_draw();
    }
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
