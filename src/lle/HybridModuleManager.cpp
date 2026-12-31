#include "diagnostics/Missing.hpp"
#include "lle/HybridModuleManager.hpp"
#include "diagnostics/HleTiming.hpp"
#include <iomanip>
#include <sstream>
#include <cstdlib>
#include <cstdio>
namespace nova {
namespace {
std::string import_name(const std::string& module,uint32_t nid) {
    std::ostringstream message;
    message<<module<<" NID=0x"<<std::hex<<std::setw(8)<<std::setfill('0')<<nid;
    return message.str();
}
}
bool HybridModuleManager::has_host_import(const Ppu& p,std::string_view module,uint32_t nid) const {
    const Key key{std::string(module),nid};
    if(exports.contains(key) || !resolve_hle(module,nid)) return false;
    return std::ranges::any_of(imports,[&](const auto& imp) {
        return imp.second==key && p.can_fetch(imp.first);
    });
}
void HybridModuleManager::add_export(std::string module,uint32_t nid,uint32_t entry,uint32_t toc) {
    if((entry&3) || !exports.emplace(Key{module,nid},Guest{entry,toc}).second)
        throw std::runtime_error("invalid or duplicate guest export");
}
void HybridModuleManager::bind(uint32_t stub,std::string module,uint32_t nid) {
    if((stub&3) || !imports.emplace(stub,Key{module,nid}).second)
        throw std::runtime_error("invalid or duplicate import");
}
unsigned HybridModuleManager::instructions_before_import(uint64_t pc,unsigned limit) const {
    const auto it=imports.lower_bound(pc);
    if(it==imports.end()) return limit;
    const auto until=(it->first-pc)/4;
    return until<limit?static_cast<unsigned>(until):limit;
}
bool HybridModuleManager::invoke(Ppu& cpu,HleTiming* timing) const {
    if(imports.empty() || cpu.pc<imports.begin()->first || cpu.pc>imports.rbegin()->first)
        return false;
    auto i=imports.find(cpu.pc);
    if(i==imports.end()) return false;
    cpu.fetch(cpu.pc);
    // Direct binding skips the PPU import stub's TOC spill.
    if(cpu.gpr[1]) {
        // r1 is a guest effective address, not necessarily a low RAM address.
        if(cpu.gpr[1]>UINT32_MAX-47u) throw std::out_of_range("invalid guest linkage area");
        const auto phys=cpu.translate(cpu.gpr[1]+40,8,MemoryManager::Write);
        auto toc=cpu.gpr[2];
        if constexpr(std::endian::native==std::endian::little) toc=std::byteswap(toc);
        std::memcpy(cpu.memory.data()+phys,&toc,sizeof(toc));
    }
    if(auto e=exports.find(i->second);e!=exports.end()) {
        auto [entry,toc]=e->second;
        cpu.fetch(entry);
        cpu.gpr[2]=toc;
        cpu.pc=entry;
        return true;
    }
    const auto& [module,nid]=i->second;
    static const bool profile=std::getenv("NOVA_HLE_PROFILE")!=nullptr;
    if(profile) {
        static thread_local std::map<uint32_t,unsigned> counts;
        static thread_local uint64_t last=thread_clock();
        counts[nid]++;
        auto now=thread_clock();
        if(now-last>10000000) {
            std::fprintf(stderr,"HLE interval");
            for(auto [id,n]:counts) if(n>=5) std::fprintf(stderr," %08x=%u",id,n);
            std::fprintf(stderr,"\n");
            counts.clear();last=now;
        }
    }
    auto fn=resolve_hle(module,nid);
    if(!fn && explore_missing()) {
        missing_calls().guest(import_name(module,nid),cpu.gpr);
        const bool offline=module.starts_with("sceNp") || module.starts_with("cellNet") ||
            module=="sys_net" || module.starts_with("cellHttp") || module=="cellSsl";
        cpu.gpr[3]=offline?0x80010003u:0;
        cpu.pc=cpu.lr&~uint64_t(3);
        return true;
    }
    if(!fn) throw std::runtime_error("unresolved import "+import_name(module,nid));
    auto stub=cpu.pc;
    static const char* trace=std::getenv("NOVA_TRACE_MODULE");
    auto arg=cpu.gpr[3];
    try {
        if(timing) timing->measure([&]{fn(cpu);});
        else fn(cpu);
    }
    catch(const std::exception& e) {
        throw std::runtime_error(import_name(module,nid)+": "+e.what());
    }
    if(profile && module=="cellSpurs" && (cpu.gpr[3]&0xffff0000u)==0x80410000u) {
        static thread_local unsigned errors=0;
        if(errors++<16) std::fprintf(stderr,"SPURS thread=%u nid=%08x result=%08x\n",
            cpu.id,nid,unsigned(cpu.gpr[3]));
    }
    if(trace && module==trace)
        std::fprintf(stderr,"%s %08x caller=%08x arg=%08x r4=%llx r5=%llx r6=%llx result=%08x\n",
            module.c_str(),nid,unsigned(cpu.lr),unsigned(arg),
            static_cast<unsigned long long>(cpu.gpr[4]),static_cast<unsigned long long>(cpu.gpr[5]),
            static_cast<unsigned long long>(cpu.gpr[6]),unsigned(cpu.gpr[3]));
    if(cpu.pc==stub) cpu.pc=cpu.lr&~uint64_t(3);
    return true;
}
}
