#include "lle/HybridModuleManager.hpp"
#include <iomanip>
#include <sstream>

namespace nova {
namespace {
struct Counts {
    unsigned hle{}, lle{}, missing{}, invalid{};
    unsigned total() const { return hle+lle+missing+invalid; }
};

void summary(std::ostream& out,const Counts& counts) {
    out<<"imports="<<counts.total()<<" HLE="<<counts.hle<<" LLE="<<counts.lle
       <<" missing="<<counts.missing<<" invalid="<<counts.invalid<<'\n';
}
}

bool HybridModuleManager::check_imports(const Ppu& cpu,std::ostream& log) const {
    Counts total;
    std::map<std::string,Counts> modules;
    std::ostringstream issues;
    issues<<std::hex<<std::setfill('0');
    for(const auto& [address,key]:imports) {
        const auto& [name,nid]=key;
        auto& counts=modules[name];
        auto guest=exports.find(key);
        const char* reason=nullptr;
        if(!cpu.pages.allows(address,4,MemoryManager::Execute)) {
            reason="invalid-stub";
            ++counts.invalid;
        } else if(guest!=exports.end()) {
            if(cpu.pages.allows(guest->second.entry,4,MemoryManager::Execute))
                ++counts.lle;
            else {
                reason="invalid-export";
                ++counts.invalid;
            }
        } else if(resolve_hle(name,nid)) {
            ++counts.hle;
        } else {
            reason="missing";
            ++counts.missing;
        }
        if(reason) {
            issues<<reason<<" "<<name<<" NID=0x"<<std::setw(8)<<nid
                  <<" PC=0x"<<std::setw(8)<<address;
            if(guest!=exports.end()) issues<<" entry=0x"<<std::setw(8)<<guest->second.entry;
            issues<<'\n';
        }
    }
    for(const auto& [name,c]:modules) {
        total.hle+=c.hle;
        total.lle+=c.lle;
        total.missing+=c.missing;
        total.invalid+=c.invalid;
    }
    log<<"Static check (no PPU execution) modules="<<modules.size()<<" ";
    summary(log,total);
    for(const auto& [name,c]:modules) {
        log<<"  "<<name<<" ";
        summary(log,c);
    }
    log<<issues.str();
    return !total.missing && !total.invalid;
}
}
