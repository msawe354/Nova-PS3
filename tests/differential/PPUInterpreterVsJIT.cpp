#include "jit/JITManager.hpp"
#include "core/Emulator.hpp"
#include <random>
#include <iostream>
int main() {
    nova::JITManager jit;
    std::mt19937 rng(101);
    for(unsigned test=0;test<128;test++) {
        nova::Ppu a(4096);
        for(auto& g:a.gpr) g=(uint64_t(rng())<<32)|rng();
        const unsigned count=1+rng()%14;
        for(unsigned i=0;i<count;i++) {
            const unsigned ops[]={14,15,24};
            a.store(4*i,(ops[rng()%3]<<26)|(rng()&0x03ffffff));
        }
        a.store(4*count,0x42000000|((-4*count)&65535));
        a.ctr=100;
        auto b=a;
        for(unsigned left=(count+1)*100;left;) {
            unsigned n=jit.run(a,left);
            if(!n) {a.step(); n=1;}
            if(n>left) return 1;
            for(unsigned j=0;j<n;j++) b.step();
            if(a.pc!=b.pc || a.gpr!=b.gpr || a.ctr!=b.ctr) return 2;
            left-=n;
        }
    }
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
    if(jit.compiled()<100) return 3;
#endif
    nova::Ppu c(4096);
    c.store(0,0x38630001); c.store(4,0x4200fffc);
    c.ctr=200;
    for(int i=0;i<20;++i) if(!jit.run(c,2)) c.step();
    c.pc=0;
    c.store(0,0x38630002);
    auto old=c.gpr[3];
    if(!jit.run(c,2)) c.step();
    if(c.gpr[3]!=old+2) return 4;
    c.pc=0; c.ctr=100; c.gpr[3]=0;
    try { nova::execute(c,51); return 5; } catch(const std::runtime_error&) {}
    if(c.gpr[3]!=52 || c.pc!=4 || c.ctr!=75) return 6;
    std::cout<<"Compiled blocks: "<<jit.compiled()<<'\n';
}
