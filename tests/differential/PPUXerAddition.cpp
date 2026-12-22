#include "cpu/ppu/PPU.hpp"
#include <iostream>

using U = uint64_t;
using W = uint32_t;
enum Operand { reg, zero, ones };
enum CarryIn { clear, set, previous };
struct Form { unsigned xo; bool complement, writes_ca; Operand rhs; CarryIn input; };
constexpr Form forms[] = {
    {266,false,false,reg,clear}, {10,false,true,reg,clear}, {138,false,true,reg,previous},
    {202,false,true,zero,previous}, {234,false,true,ones,previous}, {40,true,false,reg,set},
    {8,true,true,reg,set}, {136,true,true,reg,previous}, {200,true,true,zero,previous},
    {232,true,true,ones,previous}, {104,true,false,zero,set}
};
constexpr W spr1(unsigned xo,unsigned r) { return (31u<<26)|(r<<21)|(1<<16)|(xo<<1); }

// An independent one-bit full adder, with no host signed arithmetic. PPC64
// overflow compares carry into and out of the sign bit of the complete sum.
struct Result { U value; bool ca,ov; };
Result reference(Form f,U ra,U rb,bool ca) {
    U a=f.complement?~ra:ra, b=f.rhs==reg?rb:f.rhs==ones?~U{0}:0, v=0;
    bool carry=f.input==set || (f.input==previous && ca), into_sign=false;
    for(unsigned bit=0;bit<64;++bit) {
        if(bit==63) into_sign=carry;
        unsigned n=((a>>bit)&1)+((b>>bit)&1)+carry;
        v|=U(n&1)<<bit;
        carry=n>=2;
    }
    return {v,f.writes_ca?carry:ca,into_sign!=carry};
}

int main() {
    nova::Ppu p(64);
    constexpr U edge[]={0,1,2,0x7ffffffffffffffeULL,0x7fffffffffffffffULL,
        0x8000000000000000ULL,0x8000000000000001ULL,0xfffffffffffffffeULL,~U{0}};
    unsigned count=0;
    try {
        // First check OE independently from XER SPR access.
        p.gpr[1]=edge[4]; p.gpr[2]=1;
        p.step_fetched((31u<<26)|(3<<21)|(1<<16)|(2<<11)|(1<<10)|(266<<1)|1); // addo.
        if(p.gpr[3]!=edge[5] || p.cr!=0x90000000u) return 1;
        for(auto f:forms) for(U a:edge) for(U b:edge) for(unsigned seed=0;seed<8;++seed)
            for(unsigned mode=0;mode<4;++mode) for(unsigned rt:{1u,2u,3u}) {
                bool ca=seed&1, ov=seed&2, so=seed&4, oe=mode&2, rc=mode&1;
                auto r=reference(f,a,b,ca);
                p.gpr[1]=a; p.gpr[2]=b; p.gpr[5]=(W(seed)<<29)|0x55u;
                p.step_fetched(spr1(467,5)); // mtxer
                p.cr=0xdbadcafeu;
                unsigned rb=f.rhs==reg?2:0;
                p.step_fetched((31u<<26)|(rt<<21)|(1<<16)|(rb<<11)|(W(oe)<<10)|(f.xo<<1)|W(rc));
                p.step_fetched(spr1(339,6)); // mfxer
                if(oe) { ov=r.ov; so|=ov; }
                W xer=(W(so)<<31)|(W(ov)<<30)|(W(r.ca)<<29)|0x55u;
                W flags=((r.value>>63)?8:r.value?4:2)|W(so);
                W cr=rc?(flags<<28)|0x0badcafeu:0xdbadcafeu;
                if(p.gpr[rt]!=r.value || p.gpr[6]!=xer || p.cr!=cr) {
                    std::cerr<<"XO="<<f.xo<<" OE="<<oe<<" Rc="<<rc<<" RT="<<rt
                        <<" a="<<std::hex<<a<<" b="<<b<<" XER seed="<<seed
                        <<" got (result,XER,CR)="<<p.gpr[rt]<<','<<p.gpr[6]<<','<<p.cr
                        <<" expected "<<r.value<<','<<xer<<','<<cr<<'\n';
                    return 2;
                }
                ++count;
            }
        // Reserved XER bits are not backed by other machine state.
        p.gpr[5]=~U{0}; p.step_fetched(spr1(467,5)); p.step_fetched(spr1(339,6));
        if(p.gpr[6]!=0xe000007full) return 3;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 4; }
    std::cout<<count<<" PPC64 addition/XER vectors passed\n";
}
