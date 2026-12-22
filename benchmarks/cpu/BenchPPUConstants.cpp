#include "jit/JITManager.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>

int main() {
    nova::Ppu cpu(256);
    // lis; ori; sldi; oris; ori; xoris; xori; srdi; bdnz. All inputs are
    // original fixed values. Cap each call to a small scheduler-like quantum.
    const uint32_t words[]={0x3c608001,0x60639876,0x786307c6,0x6463fedc,0x6063ba98,
        0x6c638000,0x68638001,0x78647482,0x4200ffe0};
    for(unsigned i=0;i<9;++i) cpu.store(i*4,words[i]);
    nova::JITManager jit;
    constexpr unsigned trips=100000;
    std::array<double,11> ms{};
    for(auto& time:ms) {
        cpu.pc=0;cpu.ctr=trips;
        auto start=std::chrono::steady_clock::now();
        for(unsigned left=9*trips;left;) {
            auto n=jit.run(cpu,std::min(left,126u)); if(!n) { cpu.step(); n=1; }
            left-=n;
        }
        time=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        if(cpu.pc!=36 || cpu.ctr || cpu.gpr[3]!=0x800198767edc3a99ull ||
           cpu.gpr[4]!=(cpu.gpr[3]>>18)) return 1;
    }
    std::sort(ms.begin(),ms.end());
    std::cout<<"900000 guest instructions, 126-instruction cap, median "<<ms[5]<<" ms\n";
}
