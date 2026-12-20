#include "loader/elf/ELFLoader.hpp"
#include <cstring>
#include <iostream>
#include <sstream>
#include <fstream>

int main() {
    using namespace nova;
    {
        Ppu p(256);
        p.store(0,0x39600003); // process_exit
        p.store(4,0x44000002);
        p.store(32,0x90400080); // stw r2,128(0)
        p.store(36,0x4e800020);
        auto add=resolve_hle("sysPrxForUser",0x2c847572);
        for(unsigned descriptor:{64,72}) {
            p.store(descriptor,32);
            p.store(descriptor+4,descriptor);
            p.gpr[3]=descriptor;
            add(p);
            if(p.gpr[3]) return 6;
        }
        p.gpr[3]=7;
        if(execute(p,6)!=7 || p.load(128)!=64 || !p.exit_handlers.empty()) return 7;
    }
    Ppu image(1024);
    image.store(0,0x7f454c46);
    image.store(4,0x02020100);
    image.store(16,0x00020015);
    image.store(20,1);
    image.store(28,256);
    image.store(36,64);
    image.store(52,0x00400038);
    image.store(56,0x00020000);
    image.store(64,1);
    image.store(68,7);
    image.store(100,1024);
    image.store(108,1024);
    image.store(120,0x60000002);
    image.store(140,512);
    image.store(164,32);
    image.store(256,0x38600300); // li r3,768
    image.store(260,0x4800007d); // bl 384
    image.store(264,0x39600003);
    image.store(268,0x44000002);
    image.store(400,0x3860002a); // guest replacement
    image.store(404,0x4e800020);
    image.store(512,32);
    image.store(516,0x1b434cec);
    image.store(536,576);
    image.store(540,620);
    image.store(576,0x2c000001);
    image.store(580,1);
    image.store(592,704);
    image.store(596,720);
    image.store(600,724);
    std::memcpy(image.memory.data()+704,"sys_libc",9);
    image.store(720,0x2f45d39c);
    image.store(724,384);
    image.store(768,0x50505500);
    // Exercise the same executable with a missing binding and with a valid HLE binding.
    auto save=[&](const char* name) {
        std::ofstream out(name,std::ios::binary);
        out.write(reinterpret_cast<const char*>(image.memory.data()),image.memory.size());
        if(!out) throw std::runtime_error("could not create test ELF");
    };
    image.store(720,0xdeadbeef);
    save("missing-import.elf");
    image.store(720,0x2f45d39c);
    save("resolved-import.elf");
    HybridModuleManager modules;
    {
        auto cpu=load_elf(image.memory,&modules);
        std::ostringstream report;
        if(!modules.check_imports(cpu,report) || !report.str().contains("imports=1 HLE=1 LLE=0") ||
           cpu.pc!=256 || cpu.gpr[3]!=0) return 8;
        if(execute(cpu,20,&modules)!=3) return 1;
        cpu.gpr[3]=800; cpu.gpr[4]=768; cpu.gpr[5]=4;
        resolve_hle("sys_libc",0x831d70a5)(cpu);
        if(cpu.load(800)!=0x50505500) return 2;
        cpu.gpr[3]=cpu.memory.size()-2;
        try { resolve_hle("sys_libc",0x5b162b7f)(cpu); return 3; }
        catch(const std::out_of_range&) {}
    }
    image.store(528,640);
    image.store(532,668);
    image.store(640,0x1c000001);
    image.store(644,1);
    image.store(656,704);
    image.store(660,720);
    image.store(664,728);
    image.store(728,736);
    image.store(736,400);
    image.store(740,0xabcd);
    auto cpu=load_elf(image.memory,&modules);
    std::ostringstream report;
    if(!modules.check_imports(cpu,report) || !report.str().contains("imports=1 HLE=0 LLE=1")) return 9;
    if(execute(cpu,20,&modules)!=42 || cpu.gpr[2]!=0xabcd) return 4;
    cpu.store(576,0);
    try { HybridModuleManager invalid; invalid.read_parameters(cpu,512); return 5; }
    catch(const std::runtime_error&) {}
    std::cout<<"host strlen=3, guest override=42\n";
}
