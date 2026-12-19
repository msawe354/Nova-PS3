#pragma once
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace nova {
class MemoryManager {
public:
    enum Access : unsigned { Execute=1, Write=2, Read=4 };
    static constexpr size_t page=4096;
    explicit MemoryManager(size_t bytes):size(bytes),rights((bytes+page-1)/page,7) {}
    void clear() { rights.assign(rights.size(),0); }
    void map(uint64_t addr,uint64_t len,unsigned flags) {
        bounds(addr,len);
        if(flags>7) throw std::invalid_argument("page flags");
        if(len) for(auto i=addr/page;i<=(addr+len-1)/page;++i) rights[i]|=flags;
    }
    void protect(uint64_t addr,uint64_t len,unsigned flags) {
        bounds(addr,len);
        if(flags>7 || addr%page || len%page) throw std::invalid_argument("page alignment");
        for(auto i=addr/page;i<(addr+len)/page;++i) rights[i]=flags;
    }
    bool allows(uint64_t addr,uint64_t len,Access access) const {
        if(addr>size || len>size-addr) return false;
        if(len) for(auto i=addr/page;i<=(addr+len-1)/page;++i)
            if(!(rights[i]&access)) return false;
        return true;
    }
    void require(uint64_t addr,uint64_t len,Access access) const {
        if(!allows(addr,len,access)) throw std::out_of_range("guest memory access denied");
    }
private:
    size_t size;
    std::vector<uint8_t> rights;
    void bounds(uint64_t addr,uint64_t len) const {
        if(addr>size || len>size-addr) throw std::out_of_range("guest memory range");
    }
};
}
