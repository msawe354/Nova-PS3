#include "lle/HybridModuleManager.hpp"
namespace nova {
// Static, already relocated guest addresses. Function entries only.
void HybridModuleManager::read_parameters(const Ppu& cpu,uint32_t param,
                                           const std::map<uint32_t,unsigned>& inferred_counts) {
    uint64_t base=param;
    cpu.pages.require(base,32,MemoryManager::Read);
    if(cpu.load(base)<32 || cpu.load(base+4)!=0x1b434cec)
        throw std::runtime_error("invalid PRX parameters");
    unsigned remaining=8192;
    for(bool importing:{false,true}) {
        uint64_t pos=cpu.load(base+(importing?24:16)),end=cpu.load(base+(importing?28:20));
        if(pos>end || (pos|end)&3) throw std::runtime_error("invalid PRX table");
        cpu.pages.require(pos,end-pos,MemoryManager::Read);
        while(pos<end) {
            unsigned len=cpu.load(pos)>>24;
            if(len<28 || len%4 || len>end-pos || !remaining--)
                throw std::runtime_error("bad PRX record size");
            unsigned count=cpu.load(pos+4)&0xffff;
            if(importing) {
                auto recovered=inferred_counts.find(uint32_t(pos));
                if(recovered!=inferred_counts.end()) count=recovered->second;
            }
            if(count>remaining || (cpu.load(pos+8)!=0))
                throw std::runtime_error("unsupported PRX variable imports or excessive functions");
            remaining-=count;
            uint64_t name=cpu.load(pos+16),ids=cpu.load(pos+20),ptrs=cpu.load(pos+24);
            pos+=len;
            if(!name && !importing) continue; // module lifecycle exports
            std::string module;
            for(unsigned i=0;i<64;++i) {
                cpu.pages.require(name+i,1,MemoryManager::Read);
                auto ch=cpu.memory[name+i];
                if(!ch) break;
                if(ch<32 || ch>126) throw std::runtime_error("invalid module name");
                module+=char(ch);
            }
            if(module.empty() || module.size()==64) throw std::runtime_error("invalid module name length");
            cpu.pages.require(ids,4*count,MemoryManager::Read);
            cpu.pages.require(ptrs,4*count,MemoryManager::Read);
            for(unsigned i=0;i<count;++i) {
                auto id=cpu.load(ids+4*i);
                uint64_t ptr=cpu.load(ptrs+4*i);
                if(importing) bind(ptr,module,id);
                else add_export(module,id,cpu.load(ptr),cpu.load(ptr+4));
            }
        }
    }
}
}
