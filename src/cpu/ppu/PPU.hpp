#pragma once
#include "memory/MemoryManager.hpp"
#include "memory/mmio/MMIORegion.hpp"
#include "hle/system/SysutilContext.hpp"
#include <array>
#include <bit>
#include <cstring>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace nova {
struct Ppu {
    using Word = std::uint32_t;
    using Address = std::uint64_t;
    std::array<Address, 32> gpr{};
    std::array<double,32> fpr{};
    Address pc{}, lr{}, ctr{};
    struct { Address source{},initialized{},size{},thread_pointer{}; } tls;
    Word cr{};
    bool summary_overflow{};
    std::vector<std::uint8_t> memory;

    MemoryManager pages;
    SysutilContext sysutil;
    std::array<std::shared_ptr<MMIORegion>,5> raw_spu{};
    MMIORegion& raw_device(Address a) const {
        auto index=(a-0xe0000000ull)>>20;
        if((a&3) || index>=raw_spu.size() || !raw_spu[index])
            throw std::out_of_range("unmapped raw SPU");
        return *raw_spu[index];
    }
    explicit Ppu(std::size_t bytes) : memory(bytes),pages(bytes) {}

    Word read_word(Address a,MemoryManager::Access access) const {
        pages.require(a,4,access);
        Word w;
        std::memcpy(&w,memory.data()+a,4);
        if constexpr(std::endian::native==std::endian::little) w=std::byteswap(w);
        return w;
    }
    Word fetch(Address a) const {
        if(a&3) throw std::runtime_error("unaligned instruction");
        return read_word(a,MemoryManager::Execute);
    }
    Word load(Address a) const {
        if(a>=0xe0000000ull) return raw_device(a).read(a&0xfffff);
        return read_word(a,MemoryManager::Read);
    }
    void store(Address a,Word w) {
        if(a>=0xe0000000ull) return raw_device(a).write(a&0xfffff,w);
        pages.require(a,4,MemoryManager::Write);
        if constexpr(std::endian::native==std::endian::little) w=std::byteswap(w);
        std::memcpy(memory.data()+a,&w,4);
    }
    void step();
};
}
