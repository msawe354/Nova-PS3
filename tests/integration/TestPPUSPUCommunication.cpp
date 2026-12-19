#include "cpu/ppu/PPU.hpp"
#include "spu/SPU.hpp"

int main() {
    nova::Ppu p(512);
    nova::Spu s;
    using D=nova::Spu::Dma;
    // il r1,128 ; lqd r2,0(r1) ; ai r2,r2,-1 ; stqd r2,1(r1)
    p.store(0,0x40804001);
    p.store(4,0x34000082);
    p.store(8,0x1cffc102);
    p.store(12,0x24004082);
    for(unsigned i=0;i<4;++i) p.store(256+4*i,i*10);
    s.transfer(D::Get,p.memory,0,0,32);
    s.transfer(D::Get,p.memory,256,128,16);
    for(int i=0;i<5;++i) s.step();
    if(!s.stopped || s.pc!=20) return 1;
    s.transfer(D::Put,p.memory,272,144,16);
    for(unsigned i=0;i<4;++i) if(p.load(272+4*i)!=i*10-1) return 2;
    try { s.transfer(D::Put,p.memory,0xfffffff0,0,32); return 3; }
    catch(const std::out_of_range&) {}
    try { s.transfer(D::Get,p.memory,0,3,16); return 4; }
    catch(const std::out_of_range&) {}
}
