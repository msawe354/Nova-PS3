#include "spu/SPU.hpp"
#include <cmath>
int main() {
    nova::Spu p;
    auto run=[&](unsigned op,unsigned b=2) {
        p.pc=0;p.store_quad(0,{(op<<21)|(b<<14)|(1<<7)|3,0,0,0});p.step();
    };
    auto& out=p.reg[3];
    for(float x:{1.f,1.25f,3.14159f,16.f,1234.f}) for(unsigned op:{0x1b8,0x1b9}) {
        p.reg[1].fill(std::bit_cast<unsigned>(x));
        run(op);run(0x3d4,3);
        float expected=op==0x1b8?1/x:1/std::sqrt(x);
        if(std::abs(std::bit_cast<float>(out[0])/expected-1)>.0006f) return 1;
    }
    p.reg[1]={0x40000000,0,0,0};p.reg[2]={0x40080000,0,0,0};
    struct Row {unsigned opcode;double expected;};
    for(auto r:std::initializer_list<Row>{{0x2cc,5},{0x2cd,-1},{0x2ce,6},
            {0x35c,7},{0x35d,5},{0x35e,-5},{0x35f,-7}}) {
        out={0x3ff00000,0,0,0};run(r.opcode);
        if(std::bit_cast<double>((uint64_t(out[0])<<32)|out[1])!=r.expected) return 2;
    }
    for(unsigned op:{0x3c3,0x3cb,0x2c3,0x2cb}) {
        run(op);if(out[0] || out[3]!=(op&256?UINT32_MAX:0)) return 3;
    }
    run(0x3bf,8);if(out[0] || !out[3]) return 4;
    run(0x3b8);run(0x3b9,3);if(out!=p.reg[1]) return 5;
    run(0x253);if(out[0]!=0x00480040) return 6;
    run(0x1ab,0);if(out[0]!=4 || p.pc!=4) return 7;
}
