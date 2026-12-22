#include "jit/JITManager.hpp"
#include <array>
#include <iostream>

using W=uint32_t;
using U=uint64_t;
static W logical(unsigned op,unsigned dst,unsigned src,W imm) {
    return (op<<26)|(src<<21)|(dst<<16)|imm;
}
static W shift(bool left,unsigned dst,unsigned src,unsigned count,bool rc=false) {
    unsigned sh=left?count:(64-count)&63, m=left?63-count:count;
    return (30u<<26)|(src<<21)|(dst<<16)|((sh&31)<<11)|((m&31)<<6)|(m&32)
        |(unsigned(left)<<2)|((sh&32)>>4)|rc;
}
int main() {
    unsigned checked=0;
    for(unsigned n=0;n<64;++n) for(unsigned alias:{0u,1u}) {
        // Generate 64-bit constants and then exercise distinct/aliased
        // source, target, r0, bit 31 of the literal, and all shift counts.
        const unsigned dst=alias?0:4;
        const W hi=(n&1)?0xfedcu:0x7edcu;
        std::array<W,9> words{
            0x3c608001u, // lis r3,0x8001
            logical(24,3,3,0x9876),
            shift(true,0,3,32),
            logical(25,dst,0,hi),
            logical(24,dst,dst,0xba98),
            logical(27,dst,dst,(n&2)?0x8000:0x1234),
            logical(26,dst,dst,0x8001),
            shift(false,8,dst,n),
            0x4200ffe0u // bdnz -32
        };
        nova::Ppu cpu(256);
        for(unsigned i=0;i<words.size();++i) cpu.store(4*i,words[i]);
        cpu.cr=0x134ad902; cpu.write_xer(0xe0000012);
        constexpr unsigned trips=13;
        cpu.ctr=trips; auto reference=cpu;
        constexpr unsigned total=9*trips;
        for(unsigned i=0;i<total;++i) reference.step();
        U expected=(0x8001987600000000ull|(U(hi)<<16)|0xba98)^
            (U((n&2)?0x8000:0x1234)<<16)^0x8001;
        if(reference.gpr[dst]!=expected || reference.gpr[8]!=(expected>>n)) return 1;

        nova::JITManager jit;
        for(unsigned i=0;i<7;++i) if(jit.run(cpu,total)!=0) return 2;
        if(jit.supported()) {
            auto executed=jit.run(cpu,total);
            if(executed!=total) {
                std::cerr<<"native guest instructions "<<executed<<'/'<<total<<" for shift "<<n<<'\n';
                return 3;
            }
        } else for(unsigned i=0;i<total;++i) cpu.step();
        if(cpu.gpr!=reference.gpr || cpu.pc!=reference.pc || cpu.ctr!=0 ||
           cpu.cr!=reference.cr || cpu.read_xer()!=reference.read_xer()) return 4;
        ++checked;
    }
    // An Rc rotate is not a pure GPR shift. End the block BEFORE the record
    // form, then handle it (incl. SO) with the interpreter.
    if(nova::JITManager::supported()) {
        nova::Ppu p(64); nova::JITManager jit;
        p.gpr[1]=1; p.summary_overflow=true; p.cr=0x23456789;
        p.store(0,shift(true,2,1,63)); p.store(4,shift(false,3,2,0,true));
        for(unsigned i=0;i<7;++i) jit.run(p,2);
        if(jit.run(p,2)!=1 || p.pc!=4 || p.cr!=0x23456789) return 5;
        p.step(); if(p.pc!=8 || p.gpr[3]!=(U{1}<<63) || p.cr!=0x93456789) return 6;
    }
    // An arbitrary MD mask with the same primary opcode is not a shift.
    if(nova::JITManager::supported()) {
        nova::Ppu p(64); nova::JITManager jit;
        p.store(0,shift(false,3,1,10)); p.store(4,shift(false,4,3,10)^(1u<<6));
        for(unsigned i=0;i<7;++i) jit.run(p,2);
        if(jit.run(p,2)!=1 || p.pc!=4) return 7;
    }
    std::cout<<checked<<(nova::JITManager::supported()?" native/interpreter":" interpreter-only")
        <<" constant-building cases passed\n";
}
