#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <memory>
#include <vector>

namespace nova::rsx {
struct Context;
struct IoMap {
    static constexpr uint32_t page=1u<<20, limit=256*page;
    struct Region { uint32_t ea,io,size; };
    std::vector<Region> regions;
    bool loaded{};
    std::shared_ptr<Context> context;

    std::optional<uint32_t> translate(uint64_t addr,bool reverse) const {
        for(auto r:regions) {
            auto from=reverse?r.io:r.ea;
            if(addr>=from && addr-from<r.size)
                return uint32_t((reverse?r.ea:r.io)+(addr-from));
        }
        return {};
    }
    bool erase(uint64_t addr,bool byIo) {
        return std::erase_if(regions,[&](Region r){ return (byIo?r.io:r.ea)==addr; })!=0;
    }
    std::optional<uint32_t> insert(uint64_t ea,uint64_t size,std::optional<uint64_t> fixed) {
        if(!size || size>limit || ea>0x100000000ull-size || ((ea|size)&(page-1))) return {};
        uint64_t io=fixed.value_or(0);
        if(io>limit-size || io%page) return {};
        for(auto r:regions) {
            if(ea<uint64_t(r.ea)+r.size && r.ea<ea+size) return {};
            if(io<r.io+r.size && r.io<io+size) {
                if(fixed) return {};
                io=r.io+r.size;
            }
        }
        if(io>limit-size) return {};
        auto at=std::lower_bound(regions.begin(),regions.end(),io,
            [](Region r,uint64_t addr){ return r.io<addr; });
        regions.insert(at,Region{uint32_t(ea),uint32_t(io),uint32_t(size)});
        return uint32_t(io);
    }
};
}
