#pragma once
#include "memory/MemoryManager.hpp"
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
    Address pc{}, lr{}, ctr{};
    struct { Address source{},initialized{},size{},thread_pointer{}; } tls;
    Word cr{};
    bool summary_overflow{};
    std::vector<std::uint8_t> memory;

    MemoryManager pages;
    SysutilContext sysutil;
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
    Word load(Address a) const { return read_word(a,MemoryManager::Read); }
    void store(Address a,Word w) {
        pages.require(a,4,MemoryManager::Write);
        if constexpr(std::endian::native==std::endian::little) w=std::byteswap(w);
        std::memcpy(memory.data()+a,&w,4);
    }
    void step();
};
}
