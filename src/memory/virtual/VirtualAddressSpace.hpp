#pragma once
#include <cstdint>
#include <map>
#include <stdexcept>

namespace nova {
struct VirtualAddressSpace {
    struct Reservation { uint32_t bytes,page; };
    struct Object { uint32_t backing,bytes,page,mapped; bool read_only{}; };
    std::map<uint32_t,Reservation> reservations;
    std::map<uint32_t,Object> objects;
    std::map<uint32_t,uint32_t> mappings;
    uint32_t serial{0x8000000};

    uint32_t physical(uint64_t addr,uint64_t bytes,bool write) const {
        if(addr>UINT32_MAX) throw std::out_of_range("invalid mapped address");
        auto it=mappings.upper_bound(uint32_t(addr));
        if(it!=mappings.begin()) {
            --it;
            auto& obj=objects.at(it->second);
            if(write && obj.read_only) throw std::out_of_range("read-only virtual memory");
            auto delta=addr-it->first;
            if(delta<obj.bytes && bytes<=obj.bytes-delta) return obj.backing+uint32_t(delta);
        }
        throw std::out_of_range("unbacked virtual memory");
    }
};
}
