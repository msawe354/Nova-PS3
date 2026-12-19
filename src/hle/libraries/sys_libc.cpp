#include "hle/HLEModule.hpp"
#include <cstring>

namespace nova {
namespace {
void copy(Ppu& p) {
    auto d=p.gpr[3],s=p.gpr[4],n=p.gpr[5];
    s=p.translate(s,n,MemoryManager::Read);
    d=p.translate(d,n,MemoryManager::Write);
    if(n) std::memmove(p.memory.data()+d,p.memory.data()+s,n);
}
void compare(Ppu& p) {
    auto a=p.gpr[3],b=p.gpr[4],n=p.gpr[5];
    a=p.translate(a,n,MemoryManager::Read);
    b=p.translate(b,n,MemoryManager::Read);
    int result=n?std::memcmp(p.memory.data()+a,p.memory.data()+b,n):0;
    p.gpr[3]=(result>0)-(result<0);
}
void length(Ppu& p) {
    auto start=p.gpr[3],addr=start;
    for(;;) {
        auto offset=p.translate(addr,1,MemoryManager::Read);
        auto n=std::min<uint64_t>(p.memory.size()-offset,MemoryManager::page-offset%MemoryManager::page);
        auto ptr=p.memory.data()+offset;
        if(auto end=static_cast<const uint8_t*>(std::memchr(ptr,0,n))) {
            p.gpr[3]=addr-start+(end-ptr);
            return;
        }
        addr+=n;
    }
}
}
HostCall resolve_hle(std::string_view module,uint32_t nid) {
    extern void initialize_tls(Ppu&);
    if(module=="sysPrxForUser" && nid==0x744680a2) return initialize_tls;
    extern HostCall resolve_user(uint32_t);
    if(module=="sysPrxForUser") {
        if(nid==0x6bf66ea7) return copy;
        if(nid==0x2d36462b) return length;
        return resolve_user(nid);
    }
    extern HostCall system_function(std::string_view,uint32_t);
    if(module!="sys_libc") return system_function(module,nid);
    switch(nid) {
    case 0x831d70a5: // memcpy
    case 0x5b162b7f: return copy; // memmove
    case 0xc3e14cbe: return compare;
    case 0x2f45d39c: return length;
    default: return nullptr;
    }
}
}
