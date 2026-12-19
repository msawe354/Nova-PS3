#include "hle/HLEModule.hpp"
#include "filesystem/devices/DevBDVD.hpp"
#include <algorithm>

namespace nova {
struct DiscFileTable {
    struct File { std::ifstream stream; uint64_t size{},pos{}; };
    std::array<File,32> slots;
};
uint32_t disc_call(Ppu& p,uint32_t op) {
    constexpr uint32_t fault=0x8001000d,missing=0x80010006,invalid=0x80010002,
                       badfd=0x8001002a,io=0x8001002b;
    auto& s=p.sysutil;
    auto a=p.gpr[3],b=p.gpr[4],c=p.gpr[5],d=p.gpr[6];
    auto writable=[&](uint64_t addr,uint64_t n){return addr && p.pages.allows(addr,n,MemoryManager::Write);};
    auto result=[&](uint64_t n){ if(d) {p.store(d,n>>32); p.store(d+4,n);} };
    if(op==801) {
        if(!s.disc) return missing;
        if(b) return 0x80010026; // read-only disc
        if(!a || !writable(c,4)) return fault;
        std::string path;
        for(;;++a) {
            if(!p.pages.allows(a,1,MemoryManager::Read)) return fault;
            if(!p.memory[a]) break;
            if(path.size()>=1024) return invalid;
            path+=char(p.memory[a]);
        }
        if(!s.files) s.files=std::make_shared<DiscFileTable>();
        for(unsigned i=0;i<s.files->slots.size();++i) {
            auto& f=s.files->slots[i];
            if(f.stream.is_open()) continue;
            try { f.stream.open(s.disc->resolve(path),std::ios::binary|std::ios::ate); }
            catch(const std::filesystem::filesystem_error&) {return missing;}
            catch(const std::invalid_argument&) {return invalid;}
            if(!f.stream) return missing;
            auto size=f.stream.tellg();
            if(size<0) {f.stream.close(); return io;}
            f.size=uint64_t(size); f.pos=0;
            p.store(c,i+3);
            return 0;
        }
        return 0x8001002c;
    }
    if(!s.files || a<3 || a-3>=s.files->slots.size()) return badfd;
    auto& f=s.files->slots[a-3];
    if(!f.stream.is_open()) return badfd;
    if(op==804) { f.stream.close(); return 0; }
    if((d || op==818) && !writable(d,8)) return fault;
    if(op==818) {
        if(c>2) return invalid;
        auto base=c==0?0:c==1?f.pos:f.size;
        auto pos=base+b;
        if(pos>INT64_MAX) return invalid;
        f.pos=pos;
        result(pos);
        return 0;
    }
    if(op!=802) return invalid;
    auto n=std::min(c,f.size-std::min(f.size,f.pos));
    if(n) {
        if(!writable(b,n)) return fault;
        f.stream.clear();
        if(!f.stream.seekg(f.pos).read(reinterpret_cast<char*>(p.memory.data()+b),n)) return io;
        f.pos+=n;
    }
    result(n);
    return 0;
}
template<uint32_t Op> static void run_fs(Ppu& p) {p.gpr[3]=disc_call(p,Op);}
HostCall fs_function(uint32_t nid) {
    switch(nid) {
    case 0x718bf5f8: return run_fs<801>;
    case 0x4d5ff8e2: return run_fs<802>;
    case 0x2cb51f0d: return run_fs<804>;
    case 0xa397d042: return run_fs<818>;
    default: return nullptr;
    }
}
}
