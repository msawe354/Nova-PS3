#pragma once
#include "cpu/ppu/PPU.hpp"
#include "timing/Timebase.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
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
    Quad fpscr{};
    std::vector<std::uint8_t> ls = std::vector<std::uint8_t>(256*1024);
    U32 pc{};
    bool stopped{};
    U32 stop_code{};
    std::deque<U32> inbox;
    std::optional<U32> outbox,interrupt;
    bool waiting{};
    struct Signals {
        U32 config{}; // bit 0/1 selects logical OR for SNR1/SNR2, otherwise overwrite
        std::array<std::optional<U32>,2> pending;
    } signals;
    void notify_signal(unsigned which,U32 value) {
        auto& slot=signals.pending.at(which);
        if(!slot) events|=0x200u>>which; // empty -> valid latches S1/S2 even if masked
        slot=(signals.config&(1u<<which))?(slot.value_or(0)|value):value;
    }
    bool send(U32 value) {
        if(inbox.size()>=4) return false;
        const bool was_empty=inbox.empty();
        inbox.push_back(value);
        // CBEA §9.12.4: latch Mb on an empty->nonempty transition,
        // independently of the mask. The guest clears it via WrEventAck.
        constexpr U32 inbound_mailbox_event=0x10;
        if(was_empty) events|=inbound_mailbox_event;
        return true;
    }

    struct Mfc {
        U32 local{},high{},ea{},size{},tag{},mask{};
        std::optional<U32> status;
        std::optional<U32> atomic_status;
        struct List {U32 next,end,local; bool get,barrier;};
        struct Descriptor {U32 cmd,tag,local,ea,size;};
        std::vector<Descriptor> deferred; // ordered by tag behind a stalled list
        std::vector<Descriptor> barrier_queue; // oldest global BARRIER and every younger descriptor
        struct Query {U32 mask,condition;};
        std::array<std::optional<List>,32> lists;
        U32 stalled_tags{},list_status{};
        std::optional<Query> query;
        ReservationTable::Ticket reservation;
    } mfc;
    U32 event_mask{},events{};
    U32 srr0{};
    bool interrupts_enabled{};
    static constexpr U32 timer_event=0x20,reservation_event=0x400;
    void observe_reservation_loss() {
        if(mfc.reservation && !mfc.reservation->valid) {
            events|=reservation_event;
            mfc.reservation.reset(); // report this lost granule only once
        }
    }
    uint64_t (*read_ticks)()=timebase;
    uint64_t decrementer_sample{};
    U32 decrementer_value{};
    bool decrementer_running{};
    void sample_decrementer(uint64_t now) {
        if(!decrementer_running) return;
        const uint64_t elapsed=now-decrementer_sample;
        // Account for every 0 -> 0xffffffff underflow, including after
        // whole 32-bit periods while the guest was not observing channels.
        if(elapsed>decrementer_value) events|=timer_event;
        decrementer_value-=U32(elapsed);
        decrementer_sample=now;
    }
    // Synchronous MFC transfers.
    enum class Dma { Get, Put };
    void transfer(Dma cmd, Ppu& cpu, U32 ea, U32 local, U32 size) {
        bool small=size==1 || size==2 || size==4 || size==8;
        if(small && (((ea^local)&15) || (ea&(size-1)))) throw std::out_of_range("invalid short DMA");
        std::span<std::uint8_t> ram(cpu.memory);
        if (!size || size>16384 || (!small && ((ea|local|size)&15)) ||
            uint64_t(ea)+size>0x100000000ull ||
            local>ls.size() || size>ls.size()-local)
            throw std::out_of_range("invalid MFC transfer");
        if(ea>=0xf0000000u) {
            transfer_peer(cmd,cpu,ea,local,size);
            return;
        }
        // LV2 mapper objects start on 64 KiB or 1 MiB boundaries. A
        // single MFC command may span two unrelated backing allocations.
        // Validate both before touching LS, RAM or any reservation.
        auto resolve=[&](U32 address,U32 length) {
            auto physical=address;
            if(address>=0x30000000) physical=cpu.vm.physical(address,length,cmd==Dma::Put);
            else cpu.pages.require(address,length,cmd==Dma::Get?MemoryManager::Read:MemoryManager::Write);
            if(physical>ram.size() || length>ram.size()-physical)
                throw std::out_of_range("invalid MFC backing");
            return physical;
        };
        auto copy=[&](U32 physical,U32 offset,U32 length) {
            auto host=ram.subspan(physical,length);
            auto block=std::span(ls).subspan(local+offset,length);
            if(cmd==Dma::Get) std::ranges::copy(host,block.begin());
            else {
                cpu.reservations.invalidate(physical,length);
                std::ranges::copy(block,host.begin());
            }
        };
        auto first=std::min(size,65536u-(ea&65535u));
        auto head=resolve(ea,first);
        auto tail=first<size?resolve(ea+first,size-first):0;
        copy(head,0,first);
        if(first<size) copy(tail,first,size-first);
    }

    static U32 local_endian(U32 w) {
        if constexpr(std::endian::native==std::endian::little) return std::byteswap(w);
        return w;
    }
    U32 word(U32 addr) const {
        if(uint64_t(addr)+4>ls.size()) throw std::out_of_range("invalid local word");
        U32 w;
        std::memcpy(&w,ls.data()+addr,4);
        return local_endian(w);
    }
    Quad load_quad(U32 addr) const {
        if(uint64_t(addr)+16>ls.size()) throw std::out_of_range("invalid local quadword");
        Quad value;
        std::memcpy(value.data(),ls.data()+addr,16);
        for(auto& lane:value) lane=local_endian(lane);
        return value;
    }
    void store_quad(U32 addr,Quad value) {
        if(uint64_t(addr)+16>ls.size()) throw std::out_of_range("invalid local quadword");
        for(auto& lane:value) lane=local_endian(lane);
        std::memcpy(ls.data()+addr,value.data(),16);
    }

    void step(Ppu* cpu=nullptr);
    bool channel_op(Ppu* cpu,U32 code,U32 channel,Quad& data);
private:
    void transfer_peer(Dma cmd,Ppu& cpu,U32 ea,U32 local,U32 size);
};
}
