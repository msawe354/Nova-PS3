#include "cpu/ppu/PPU.hpp"
#include <bit>
#include <iostream>
#define CHECK(v) do { if(!(v)) {std::cerr<<__LINE__<<" " #v;return 1;} } while(0)

int main() {
    nova::Ppu p(4096);
    auto x=[&](unsigned op,unsigned b=2) {
        p.step_fetched((31u<<26)|(3<<21)|(1<<16)|(b<<11)|(op<<1));
    };
    for(unsigned n:{0u,1u,7u,15u}) for(unsigned hint:{0u,256u}) {
        for(int i=0;i<16;++i) p.memory[128+i]=uint8_t(i+1);
        p.gpr[1]=128+n;
        x(519+hint);
        for(unsigned i=0;i<16;++i) CHECK(p.vr[3][i]==(i+n<16?i+n+1:0));
        p.gpr[1]+=32;
        x(647+hint);
        p.gpr[1]-=32;
        x(551+hint);
        for(unsigned i=0;i<16;++i) CHECK(p.vr[3][i]==(i+n>=16?i+n-15:0));
        p.gpr[1]+=32;
        x(679+hint);
        for(unsigned i=0;i<16;++i) CHECK(p.memory[160+i]==i+1);
    }
    p.gpr[1]=128;p.gpr[3]=0x123456789abcdef0ull;
    x(660);CHECK(p.memory[128]==0xf0);
    x(532);CHECK(p.gpr[3]==0x123456789abcdef0ull);
    x(725,3);x(597,3);CHECK(p.gpr[3]==0x9abcde00);
    p.xer_count=3;x(661);x(533);CHECK(p.gpr[3]==0x9abcde00);
    for(unsigned op:{342,374,822}) x(op);
    for(unsigned op:{489,491,457,459}) {
        p.gpr[2]=0;x(op);x(op+512);CHECK(p.overflow);
    }
    p.gpr[1]=1ull<<63;p.gpr[2]=UINT64_MAX;
    x(1001);CHECK(p.overflow);x(745);CHECK(p.overflow);
    p.gpr[1]=0x80000000;x(1003);CHECK(p.overflow);x(747);CHECK(p.overflow);
    p.gpr[3]=0x8123;
    for(unsigned op:{467,339}) p.step_fetched((31u<<26)|(3<<21)|(8<<11)|(op<<1));
    CHECK(p.vrsave==0x8123);
    for(unsigned major:{59u,63u}) for(unsigned op:{24,26}) {
        p.fpr[2]=4;
        p.step_fetched((major<<26)|(3<<21)|(2<<11)|(op<<1)|1);
        CHECK(p.fpr[3]==(op==24?.25:.5));
    }
    for(unsigned mode=0;mode<4;mode++) {
        p.step_fetched((63u<<26)|(28<<21)|(mode<<12)|(134<<1));
        p.fpr[2]=2.5;
        for(unsigned op:{14,814}) {
            p.step_fetched((63u<<26)|(3<<21)|(2<<11)|(op<<1));
            CHECK(uint32_t(std::bit_cast<uint64_t>(p.fpr[3]))==(mode==2?3u:2u));
        }
    }
}
