#pragma once
#include "kernel/synchronization/EventQueues.hpp"
#include "scheduler/guest/GuestThread.hpp"
#include "memory/MemoryManager.hpp"
#include "memory/atomic/ReservationTable.hpp"
#include "memory/virtual/VirtualAddressSpace.hpp"
#include "memory/mmio/MMIORegion.hpp"
#include "hle/system/SysutilContext.hpp"
#include <array>
#include <bit>
#include <cstring>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace nova {
struct Ppu : ThreadState {
    GuestScheduler threads;
    EventQueues event_queues;
    std::vector<Word> exit_handlers;
    std::vector<std::uint8_t> memory;

    MemoryManager pages;
    VirtualAddressSpace vm;
    mutable ReservationTable reservations;
    ReservationTable::Ticket reserved;
    Address translate(Address a,Address n,MemoryManager::Access access) const {
        if(a>=0x30000000 && access!=MemoryManager::Execute)
            a=vm.physical(a,n,access==MemoryManager::Write);
        else pages.require(a,n,access);
        if(access==MemoryManager::Write) reservations.invalidate(a,n);
        return a;
    }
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
        a=translate(a,4,access);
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
        a=translate(a,4,MemoryManager::Write);
        if constexpr(std::endian::native==std::endian::little) w=std::byteswap(w);
        std::memcpy(memory.data()+a,&w,4);
    }
    void step();
    void step_fetched(Word instruction);
};
}
