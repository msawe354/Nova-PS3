#include "spu/SPU.hpp"
#include <bit>
#include <cmath>
#include <iostream>
namespace {
using U=uint32_t;using Q=nova::Spu::Quad;
void run(nova::Spu& s,U op){
    s.pc=0;for(unsigned i=0;i<4;i++)s.ls[i]=uint8_t(op>>(24-i*8));s.step();
}
U cv(bool uns,unsigned rt,unsigned ra,unsigned scale){
    return ((0x1dau+unsigned(uns))<<22)|(((155u-scale)&255)<<14)|(ra<<7)|rt;
}
void read(nova::Spu& s,U dst){run(s,(0x398u<<21)|dst);}
void write(nova::Spu& s,U src,U false_target){run(s,(0x3bau<<21)|(src<<7)|false_target);}
U oracle(U bits,unsigned scale,bool uns,U& flags){
    double value=std::ldexp(uns?double(bits):double(std::bit_cast<int32_t>(bits)),-int(scale));
    if(value==0)return 0;
    if(std::abs(value)<std::ldexp(1.,-126)){flags|=3;return 0;}
    float f=float(value); // independently correct nearest conversion toward zero
    if(std::abs(double(f))>std::abs(value))f=std::nextafter(f,0.f);
    return std::bit_cast<U>(f);
}
void check(bool value,const char* why){if(!value)throw std::runtime_error(why);}
}
int main() try {
    nova::Spu s;
    s.reg[2]={0,1,~0u,0x01000003};run(s,cv(false,3,2,0));
    check(s.reg[3]==Q{0,0x3f800000,0xbf800000,0x4b800001},"CSFLT did not truncate or lost sign");
    Q masks{0x00000f07,0x00003f07,0x00003f07,0x00000f07};
    s.reg[2].fill(~0u);s.reg[3].fill(0x251a1208);write(s,2,3);read(s,4);
    check(s.reg[3]==Q{0x251a1208,0x251a1208,0x251a1208,0x251a1208} && s.reg[4]==masks,
          "FSCRWR wrote its false target or reserved FPSCR bits escaped");
    s.reg[2]={0xf00,0x3f00,0x3f00,0xf00};write(s,2,3);Q flags=s.reg[2];
    U random=0x7e31a08b,count=0;auto next=[&](){random^=random<<13;random^=random>>17;random^=random<<5;return random;};
    for(unsigned uns=0;uns<=1;uns++)for(unsigned scale=0;scale<=127;scale++)for(unsigned j=0;j<1024;j++) {
        Q in,expected;unsigned rt=(j&1)?2:3;
        for(unsigned i=0;i<4;i++) {
            const U edge[]={0,1,2,3,~0u,~1u,0x7fffffff,0x80000000,0x01000001,0x01000003};
            in[i]=j<10?edge[(i+j)%10]:j<42?(1u<<(j-10))+(i-1u):next();
            expected[i]=oracle(in[i],scale,uns,flags[i]);
        }
        s.reg[2]=in;run(s,cv(uns,rt,2,scale));read(s,5);
        check(s.reg[rt]==expected && s.reg[5]==flags,"scaled conversion or per-slice sticky flags incorrect");
        count+=4;
    }
    s.reg[2]={0,0,0,0};write(s,2,2);s.reg[2]={1,0xffffffff,0,2};run(s,cv(false,2,2,127));read(s,4);
    check(s.reg[2]==Q{0,0,0,0x00800000} && s.reg[4]==Q{3,3,0,0},"wrong underflow slices or FPSCR clear");
    // For undefined scales use NOVA's deterministic zero, no new exceptions.
    s.reg[3].fill(0x80000001);run(s,cv(true,3,3,128));read(s,4);
    check(s.reg[3]==Q{} && s.reg[4]==Q{3,3,0,0},"undefined scale changed FPSCR");
    // A real dependent guest sequence round-trips its preferred word to the PPU mailbox.
    s.reg[2]={42,0,0,0};run(s,cv(false,3,2,4));
    run(s,(0x1d8u<<22)|(169u<<14)|(3u<<7)|4);run(s,(0x10du<<21)|(28u<<7)|4);
    check(s.outbox==42,"CSFLT/CFLTS chain did not publish 42");
    std::cout<<count<<" SPU fixed-to-float lane results, per-slice FPSCR and guest mailbox passed\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
