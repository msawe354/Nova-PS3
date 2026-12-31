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
#include <algorithm>
#include <iterator>
#include <map>
#include <span>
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
    // High static image VAs are not physical RAM or LV2 mapper objects. The
    // loader reserves real RAM (inaccessible via its low address) for them.
    struct ImageRange { uint32_t end,physical,rights; };
    std::map<uint32_t,ImageRange> image_ranges;
    // Exact compact-word address -> original native record, only for
    // validated unfinalized PSL1GHT .opd entries from the plain ELF loader.
    struct NativeOpd {uint32_t address,entry,toc;};
    std::map<uint32_t,NativeOpd> plain_opd;
    Address backing(Address a,Address n,MemoryManager::Access access) const {
        if(a>=0x30000000 && access!=MemoryManager::Execute)
            return vm.physical(a,n,access==MemoryManager::Write);
        if(a>=0x10000000 && a<0x30000000 && !image_ranges.empty()) {
            auto i=image_ranges.upper_bound(uint32_t(a));
            if(i!=image_ranges.begin()) {
                --i;
                const auto offset=a-i->first;
                const auto physical=i->second.physical+offset;
                for(;;) {
                    const auto& range=i->second;
                    if(a>=range.end || !(range.rights&access)) break;
                    if(n<=range.end-a) return physical;
                    n-=range.end-a;
                    a=range.end;
                    const auto next=uint64_t(range.physical)+range.end-i->first;
                    if(++i==image_ranges.end() || i->first!=a || i->second.physical!=next) break;
                }
            }
            throw std::out_of_range("guest ELF image access denied");
        }
        pages.require(a,n,access);
        return a;
    }
    // Readable prefix of one backing page. Sparse records can end before
    // that page ends; bytes past their guest bounds are not string padding.
    std::span<const uint8_t> read_page_chunk(Address a) const {
        const auto offset=backing(a,1,MemoryManager::Read);
        if(offset>=memory.size()) throw std::out_of_range("invalid guest backing");
        auto n=std::min<Address>(memory.size()-offset,MemoryManager::page-offset%MemoryManager::page);
        if(a>=0x10000000 && a<0x30000000 && !image_ranges.empty()) {
            const auto it=std::prev(image_ranges.upper_bound(uint32_t(a))); // validated above
            n=std::min<Address>(n,it->second.end-a);
        }
        return std::span<const uint8_t>(memory).subspan(offset,n);
    }
    bool can_fetch(Address pc) const {
        if(pc<0x10000000 || image_ranges.empty()) return pages.allows(pc,4,MemoryManager::Execute);
        try { backing(pc,4,MemoryManager::Execute); return true; }
        catch(const std::out_of_range&) { return false; }
    }
    Address translate(Address a,Address n,MemoryManager::Access access) const {
        a=backing(a,n,access);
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
