#include "cpu/ppu/PPU.hpp"
#include "cpu/ppu/vmx/VMXInterpreter.hpp"
int main() {
    nova::Ppu p(256);
    auto step=[&](unsigned op) {p.store(p.pc,op); p.step();};
    auto x=[&](unsigned code,unsigned t,unsigned b) {
        step((31u<<26)|(t<<21)|(b<<11)|(code<<1));
    };
    auto v=[&](unsigned code,unsigned t,unsigned a,unsigned b) {
        step((4u<<26)|(t<<21)|(a<<16)|(b<<11)|code);
    };
    for(unsigned i=0;i<32;++i) p.memory[128+i]=i;
    p.gpr[1]=133; p.gpr[2]=144; p.gpr[3]=176;
    x(103,1,1); x(359,2,2); x(6,3,1);
    v(43|(3<<6),1,1,2);
    x(231,1,3);
    for(unsigned i=0;i<16;++i) if(p.memory[176+i]!=5+i) return 1;
    v(908,2,31,0);
    v(128,1,1,2);
    if(nova::vmx::lane(p.vr[1],0,4)!=0x05060707) return 2;
    v(1220,1,1,1);
    v(1030,4,1,1);
    if((p.cr&0xf0)!=0x80 || p.vr[4][5]!=255) return 3;
    v(1030,4,1,2);
    if((p.cr&0xf0)!=0x20) return 4;
    x(71,1,1);
    if(nova::vmx::lane(p.vr[1],4,4)!=0x04050607) return 5;
    v(140,2,1,2);
    if(nova::vmx::lane(p.vr[2],8,4)!=0x04050607 ||
       nova::vmx::lane(p.vr[2],12,4)!=UINT32_MAX) return 6;

    using nova::vmx::put;
    using nova::vmx::lane;
    p.cr=0x12345678;
    for(unsigned w:{1u,2u,4u}) {
        unsigned size=w==4?128:w==2?64:0;
        unsigned sign=1u<<(8*w-1),mask=sign|(sign-1);
        for(unsigned i=0;i<16;i+=w) {
            put(p.vr[1],i,w,sign+1);
            put(p.vr[2],i,w,8*w+1);
        }
        auto first=[&](unsigned xo) {v(xo+size,3,1,2);return lane(p.vr[3],0,w);};
        if(first(4)!=3 || first(260)!=2 || first(516)!=sign/2 || first(772)!=(sign|sign/2)) return 7;
        if(first(2)!=sign+1 || first(258)!=8*w+1 || first(514)!=8*w+1 || first(770)!=sign+1) return 8;
        if(first(518)!=mask || first(774) || p.cr!=0x12345678) return 9;
        if(first(1542)!=mask || p.cr!=0x12345688 || first(1798) || p.cr!=0x12345628) return 10;
        p.cr=0x12345678;
    }
    for(unsigned i=0;i<16;i++) p.vr[1][i]=i+1;
    p.vr[2][15]=24;
    v(1036,3,1,2);v(1100,4,1,2);
    if(p.vr[3][0]!=4 || p.vr[3][13] || p.vr[4][2] || p.vr[4][3]!=1) return 11;
    auto word=[&](unsigned reg,unsigned i){return lane(p.vr[reg],i*4,4);};
    auto fp=[&](unsigned reg,unsigned i){return std::bit_cast<float>(word(reg,i));};
    for(unsigned i=0;i<4;i++) put(p.vr[2],i*4,4,std::array{0xfffffffd,0u,8u,0x80000000u}[i]);
    v(778,1,1,2);v(842,2,1,2);
    if(fp(2,0)!=-1.5f || fp(2,1)!=0 || fp(2,2)!=4 || fp(2,3)!=-1073741824.f ||
       fp(1,3)!=1073741824.f) return 12;
    v(1098,3,1,2);v(1034,4,1,2);
    if(p.vr[3]!=p.vr[2] || p.vr[4]!=p.vr[1]) return 13;
    v(1222,3,1,2);
    if(word(3,0) || word(3,1)!=UINT32_MAX || p.cr!=0x12345608) return 14;
    v(1478,3,1,2);if(p.cr!=0x12345688) return 15;
    v(1734,3,2,1);if(p.cr!=0x12345628) return 16;
    v(266,3,0,2);v(330,4,0,2);
    if(fp(3,2)!=0.25f || fp(4,2)!=0.5f || !std::isnan(fp(4,0))) return 17;
    v(586,3,0,2);v(650,4,0,2);v(714,5,0,2);
    if(fp(3,0)!=-1 || fp(4,0)!=-1 || fp(5,0)!=-2) return 18;
}
