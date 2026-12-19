#include "cpu/ppu/PPU.hpp"
#include <chrono>
#include <iostream>
#include <algorithm>
#include <array>

int main() {
    nova::Ppu cpu(64);
    cpu.store(0,0x38630001); // addi r3,r3,1
    cpu.store(4,0x4200fffc); // bdnz -4
    constexpr unsigned loops=1000000;
    std::array<double,9> samples{};
    for(auto& ns:samples) {
        cpu.pc=0;
        cpu.gpr[3]=0;
        cpu.ctr=loops;
        auto start=std::chrono::steady_clock::now();
        for(unsigned i=0;i<loops*2;i++) cpu.step();
        ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count()/(loops*2);
        if(cpu.pc!=8 || cpu.gpr[3]!=loops || cpu.ctr) return 1;
    }
    std::sort(samples.begin(),samples.end());
    std::cout<<"PPU addi/bdnz median: "<<samples[4]<<" ns/instruction\n";
}
