#include "jit/JITManager.hpp"
#include "core/Emulator.hpp"
#include "rsx/RSXContext.hpp"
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
#if (defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))) || (defined(__linux__) && defined(__x86_64__))
#define EXPECT_NATIVE_JIT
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
    nova::Ppu imported(4096);
    nova::HybridModuleManager modules;
    modules.bind(68,"sys_libc",0x2f45d39c); // strlen
    std::memcpy(imported.memory.data()+200,"abc",4);
    imported.pc=64;imported.lr=72;imported.ctr=32;imported.gpr[3]=200;
    imported.store(64,0x39080001); // addi r8,r8,1
    imported.store(68,0x39290001); // would modify r9 if JIT skipped the import
    imported.store(72,0x39430000); // capture HLE return in r10
    imported.store(76,0x386000c8); // next call argument
    imported.store(80,0x4200fff0); // bdnz 64
    imported.store(84,0x38680000); // exit with completed loop count
    imported.store(88,0x39600003);
    imported.store(92,0x44000002);
    nova::RuntimeStats imported_stats;
    if(nova::execute(imported,250,&modules,&imported_stats)!=32 ||
       imported.gpr[9] || imported.gpr[10]!=3) return 7;
#ifdef EXPECT_NATIVE_JIT
    if(imported_stats.compiled_steps<8) return 8;
#endif

    // A hot two-word loop must still yield at every exact 512-instruction
    // display checkpoint, even though the host could run it in one call.
    nova::Ppu timed(4096);
    timed.sysutil.gcm.context=std::make_shared<nova::rsx::Context>();
    timed.sysutil.gcm.context->base=1024;
    timed.ctr=1200;
    timed.store(0,0x38630001);timed.store(4,0x4200fffc);
    timed.store(8,0x39600003);timed.store(12,0x44000002);
    nova::RuntimeStats timed_stats;
    if(nova::execute(timed,2570,nullptr,&timed_stats)!=1200 || timed_stats.display_polls!=5) return 9;
#ifdef EXPECT_NATIVE_JIT
    if(timed_stats.compiled_steps<1024) return 10;
#endif
    std::cout<<"Compiled blocks: "<<jit.compiled()<<'\n';
}
