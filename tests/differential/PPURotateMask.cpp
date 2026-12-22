#include "cpu/ppu/PPU.hpp"
#include <iostream>

using U=uint64_t;
using W=uint32_t;

// Map each IBM-numbered destination bit back to its source, independent of
// the host rotations and shift-based masks used by the interpreter.
static U reference(U rs,U old,unsigned shift,unsigned first,unsigned last,bool word,bool insert) {
    U result=0;
    for(unsigned dst=0;dst<64;++dst) {
        const bool take=first<=last?(dst>=first && dst<=last):(dst>=first || dst<=last);
        const unsigned src=word?32+((dst+shift)&31):((dst+shift)&63);
        const U bit=take?(rs>>(63-src))&1u:insert?(old>>(63-dst))&1u:0;
        result|=bit<<(63-dst);
    }
    return result;
}
int main() {
    nova::Ppu p(64);
    unsigned vectors=0,errors=0;
    auto check=[&](W ins,unsigned dst,U want,bool rc) {
        p.cr=0xd7654321u; p.summary_overflow=true;
        try { p.step_fetched(ins); }
        catch(const std::exception& e) {
            if(errors++<2) std::cerr<<"instruction "<<std::hex<<ins<<": "<<e.what()<<'\n';
            return;
        }
        W flags=((want>>63)?8:want?4:2)|1;
        W cr=rc?(flags<<28)|0x07654321u:0xd7654321u;
        if(p.gpr[dst]!=want || p.cr!=cr) {
            if(errors++<2) std::cerr<<std::hex<<"instruction "<<ins<<" got "<<p.gpr[dst]<<','<<p.cr
                <<" expected "<<want<<','<<cr<<'\n';
        }
        ++vectors;
    };
    constexpr U rs=0x16c3f84aa92365d1ULL,old=0x5f0cbad88b7e1436ULL;
    auto clear=[&](unsigned xo,unsigned mb,unsigned n,unsigned dst,bool rc) {
        p.gpr[1]=rs; p.gpr[2]=~U{63}|n; p.gpr[3]=old;
        W ins=(30u<<26)|(1<<21)|(dst<<16)|(2<<11)|((mb&31)<<6)|(mb&32)|(xo<<1)|rc;
        auto expect=reference(rs,p.gpr[dst],n,xo==8?mb:0,xo==8?63:mb,false,false);
        check(ins,dst,expect,rc);
    };
    auto word=[&](unsigned opcode,unsigned mb,unsigned me,unsigned n,unsigned dst,bool rc) {
        p.gpr[1]=rs; p.gpr[2]=~U{31}|n; p.gpr[3]=old;
        W ins=(opcode<<26)|(1<<21)|(dst<<16)|((opcode==23?2:n)<<11)|(mb<<6)|(me<<1)|rc;
        auto expect=reference(rs,p.gpr[dst],n,32+mb,32+me,true,opcode==20);
        check(ins,dst,expect,rc);
    };
    // Independent regressions: a register-controlled 64-bit rotation, then a
    // wrapped word mask whose architecturally significant high half is nonzero.
    clear(8,0,32,3,true);
    word(21,31,0,0,3,true);
    if(errors) return 1;
    for(unsigned rc:{0u,1u}) for(unsigned dst:{1u,2u,3u}) {
        for(unsigned xo:{8u,9u}) for(unsigned n=0;n<64;++n) for(unsigned mb=0;mb<64;++mb)
            clear(xo,mb,n,dst,rc);
        for(unsigned op:{20u,21u,23u}) for(unsigned n:{0u,1u,7u,16u,31u})
            for(unsigned mb=0;mb<32;++mb) for(unsigned me=0;me<32;++me)
                word(op,mb,me,n,dst,rc);
    }
    if(errors) { std::cerr<<errors<<" mismatches\n"; return 2; }
    std::cout<<vectors<<" PPC64 word/doubleword rotate vectors passed\n";
}
