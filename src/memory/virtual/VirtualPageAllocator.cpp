#include "memory/MemoryManager.hpp"
namespace nova {
uint32_t MemoryManager::allocate(uint64_t bytes,uint32_t alignment,Owner owner) {
    if(!bytes || (alignment!=65536 && alignment!=1048576) || bytes%alignment ||
       bytes>size || bytes>UINT32_MAX) return 0;
    for(uint64_t addr=alignment;addr<=size-bytes && addr<=UINT32_MAX;addr+=alignment) {
        auto i=addr/page,end=(addr+bytes)/page;
        while(i<end && rights[i]==0) ++i;
        if(i!=end) { addr=(i*page/alignment)*alignment; continue; }
        allocations.emplace(addr,Allocation{uint32_t(bytes),owner});
        map(addr,bytes,(owner==Owner::Mapper || owner==Owner::ElfImage)?0:Read|Write);
        return static_cast<uint32_t>(addr);
    }
    return 0;
}
bool MemoryManager::release(uint64_t addr,Owner owner) {
    if(addr>UINT32_MAX) return false;
    auto it=allocations.find(static_cast<uint32_t>(addr));
    if(it==allocations.end() || it->second.owner!=owner) return false;
    protect(addr,it->second.bytes,0);
    allocations.erase(it);
    return true;
}
}
