#include "cpu/ppu/PPU.hpp"
#include "core/Emulator.hpp"
#include "jit/JITManager.hpp"
#include "lle/HybridModuleManager.hpp"
#include <cstdlib>
#include <string_view>
int main(){
#if defined(_WIN32)
    if(_putenv_s("NOVA_PPU_DIAGNOSTICS","0") || _putenv_s("NOVA_JIT","0")) return 20;
#else
    if(setenv("NOVA_PPU_DIAGNOSTICS","0",1) || setenv("NOVA_JIT","0",1)) return 20;
#endif
    nova::Ppu cpu(8192);
    cpu.store(4092,0x11223344);
    cpu.pages.protect(4096,4096,4);
    try { cpu.store(4094,0); return 1; } catch(const std::out_of_range&) {}
    if(cpu.load(4092)!=0x11223344) return 2;
    try { cpu.fetch(4096); return 3; } catch(const std::out_of_range&) {}
    cpu.store(0,0xf8640000); // std r3,0(r4)
    cpu.gpr[4]=4092;
    try { cpu.step(); return 4; } catch(const std::out_of_range&) {}
    if(cpu.load(4092)!=0x11223344 || cpu.pc) return 5;
    try { nova::execute(cpu,1); return 9; }
    catch(const std::out_of_range& error) {
        std::string_view message=error.what();
        if(!message.contains("PPU thread=1 pc=0") ||
           !message.contains("opcode=62 write ea=4092") ||
           message.contains("base=r")) return 10;
    }
    cpu.pc=4096;
    try { nova::execute(cpu,1); return 11; }
    catch(const std::out_of_range& error) {
        if(!std::string_view(error.what()).contains("pc=4096 fetch")) return 12;
    }
    cpu.pc=0;
    cpu.pages.clear();
    cpu.pages.map(0,8,1);
    if(cpu.fetch(0)!=0xf8640000) return 6;
    try { cpu.load(0); return 7; } catch(const std::out_of_range&) {}
    if(cpu.pages.allows(~0ULL,8,nova::MemoryManager::Read)) return 8;

#if defined(_WIN32)
    if(_putenv_s("NOVA_PPU_DIAGNOSTICS","1")) return 21;
#else
    if(setenv("NOVA_PPU_DIAGNOSTICS","1",1)) return 21;
#endif
    auto prepare=[](nova::Ppu& p,bool overwrite) {
        p.store(0,0x80830000); // lwz r4,0(r3)
        p.store(4,overwrite?0x38800000:0x80a40018); // addi r4,0,0 / lwz r5,24(r4)
        p.store(8,0x80a40018); // lwz r5,24(r4)
        p.store(4096,0);
        p.gpr[3]=4096;
        p.pages.protect(0,4096,nova::MemoryManager::Execute);
    };
    auto step_one=[](nova::Ppu& p) {
        try { nova::execute(p,1); }
        catch(const std::runtime_error& error) {
            return std::string_view(error.what()).contains("PPU instruction limit");
        }
        return false;
    };
    auto inspect_fault=[](nova::Ppu& p,std::string_view expected) {
        try { nova::execute(p,1); }
        catch(const std::out_of_range& error) {
            return std::string_view(error.what()).contains(expected);
        }
        return false;
    };
    nova::Ppu loaded_zero(8192);
    prepare(loaded_zero,false);
    if(!step_one(loaded_zero) ||
       !inspect_fault(loaded_zero,"opcode=32 read ea=24 base=r4 zero=yes last-write-pc=0 source-load=4096 trace=[0:")) return 22;

    nova::Ppu overwritten(8192);
    prepare(overwritten,true);
    if(!step_one(overwritten) || !step_one(overwritten) ||
       !inspect_fault(overwritten,"base=r4 zero=yes last-write-pc=4 source=not-load")) return 23;

    nova::Ppu zero_base(8192);
    zero_base.store(0,0x80a00018); // lwz r5,24(r0)
    zero_base.gpr[0]=4096;
    zero_base.pages.protect(0,4096,nova::MemoryManager::Execute);
    if(!inspect_fault(zero_base,"base=r0 zero=yes last-write=unknown source=unknown")) return 24;

    nova::Ppu switched(8192);
    prepare(switched,false);
    if(!step_one(switched)) return 25;
    switched.id=2;
    switched.pc=4;
    if(!inspect_fault(switched,"base=r4 zero=yes last-write=unknown source=unknown")) return 26;
    switched.id=1;
    switched.pc=4;
    if(!inspect_fault(switched,"base=r4 zero=yes last-write-pc=0 source-load=4096")) return 27;

    nova::Ppu after_hle(8192);
    prepare(after_hle,false);
    if(!step_one(after_hle)) return 28;
    nova::HybridModuleManager modules;
    modules.add_export("synthetic",1,8,0);
    modules.bind(4,"synthetic",1);
    try { nova::execute(after_hle,1,&modules); return 29; }
    catch(const std::runtime_error& error) {
        if(!std::string_view(error.what()).contains("PPU instruction limit")) return 30;
    }
    if(!inspect_fault(after_hle,"base=r4 zero=yes last-write=unknown source=unknown")) return 31;

    if(nova::JITManager::supported()) {
        nova::Ppu after_jit(8192);
        after_jit.store(0,0x80830000); // lwz r4,0(r3)
        after_jit.store(4,0x38c60001); // addi r6,r6,1
        after_jit.store(8,0x4200fffc); // bdnz -4
        after_jit.store(12,0x80a40018); // lwz r5,24(r4)
        after_jit.store(4096,0);
        after_jit.gpr[3]=4096;
        after_jit.ctr=8;
        after_jit.pages.protect(0,4096,nova::MemoryManager::Execute);
        if(!step_one(after_jit)) return 32;
#if defined(_WIN32)
        if(_putenv_s("NOVA_JIT","1")) return 33;
#else
        if(setenv("NOVA_JIT","1",1)) return 33;
#endif
        nova::RuntimeStats jit_stats;
        try { nova::execute(after_jit,40,nullptr,&jit_stats); return 34; }
        catch(const std::out_of_range& error) {
            if(!std::string_view(error.what()).contains(
                "base=r4 zero=yes last-write=unknown source=unknown")) return 35;
        }
        if(!jit_stats.compiled_steps) return 36;
    }
}
