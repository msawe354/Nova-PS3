#include "jit/JITManager.hpp"
#include <chrono>
#include <iostream>
#include <algorithm>
int main(){
    nova::Ppu cpu(4096);
    nova::JITManager jit;
    cpu.store(0,0x38630001);
    cpu.store(4,0x4200fffc);
    for(bool native:{false,true}) {
        std::array<double,9> samples{};
        for(auto& ms:samples) {
            cpu.pc=cpu.gpr[3]=0;
            cpu.ctr=1000000;
            auto start=std::chrono::steady_clock::now();
            unsigned left=2000000;
            while(left) {
                unsigned n=native?jit.run(cpu,left):0;
                if(!n){ cpu.step(); n=1; }
                left-=n;
            }
            ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            if(cpu.pc!=8 || cpu.gpr[3]!=1000000 || cpu.ctr) return 1;
        }
        std::sort(samples.begin(),samples.end());
        std::cout<<(native && jit.compiled()?"JIT":"Interpreter")<<" median ms: "<<samples[4]<<'\n';
    }
}
