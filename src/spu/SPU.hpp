#pragma once
#include "cpu/ppu/PPU.hpp"
#include "timing/Timebase.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <deque>
#include <optional>
#include <stdexcept>
#include <vector>

namespace nova {
struct Spu {
    using U32 = std::uint32_t;
    using Quad = std::array<U32,4>;
    std::array<Quad,128> reg{};
    std::vector<std::uint8_t> ls = std::vector<std::uint8_t>(256*1024);
    U32 pc{};
    bool stopped{};
    U32 stop_code{};
    std::deque<U32> inbox;
    std::optional<U32> outbox,interrupt;
    bool waiting{};
    bool send(U32 value) {
        if(inbox.size()>=4) return false;
        inbox.push_back(value);
        return true;
    }

    struct Mfc {
        U32 local{},high{},ea{},size{},tag{},mask{};
        std::optional<U32> status;
        std::optional<U32> atomic_status;
        ReservationTable::Ticket reservation;
    } mfc;
    U32 event_mask{},events{};
    U32 srr0{};
    bool interrupts_enabled{};
    uint64_t decrementer_start=timebase();
    U32 decrementer_value=UINT32_MAX;
    bool decrementer_expired{};
    // Synchronous MFC transfers.
    enum class Dma { Get, Put };
    void transfer(Dma cmd, Ppu& cpu, U32 ea, U32 local, U32 size) {
        bool small=size==1 || size==2 || size==4 || size==8;
        if(small && (((ea^local)&15) || (ea&(size-1)))) throw std::out_of_range("invalid short DMA");
        ea=cpu.translate(ea,size,cmd==Dma::Get?MemoryManager::Read:MemoryManager::Write);
        std::span<std::uint8_t> ram(cpu.memory);
        if (!size || size>16384 || (!small && ((ea|local|size)&15)) ||
            ea>ram.size() || size>ram.size()-ea ||
            local>ls.size() || size>ls.size()-local)
            throw std::out_of_range("invalid MFC transfer");
        auto host=ram.subspan(ea,size);
        auto block=std::span(ls).subspan(local,size);
        if(cmd==Dma::Get) std::ranges::copy(host,block.begin());
        else std::ranges::copy(block,host.begin());
    }

    U32 word(U32 addr) const {
        U32 w=0;
        for(unsigned j=0;j<4;++j) w=w*256+ls.at(addr+j);
        return w;
    }

    void step(Ppu* cpu=nullptr);
    bool channel_op(Ppu* cpu,U32 code,U32 channel,Quad& data);
};
}
