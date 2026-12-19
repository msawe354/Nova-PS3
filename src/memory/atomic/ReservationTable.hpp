#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <vector>
namespace nova {
// Guest execution is serialized at instruction boundaries.
struct ReservationTable {
    struct Line {
        uint64_t offset{};
        std::array<uint8_t,128> snapshot{};
        bool valid=true;
    };
    using Ticket=std::shared_ptr<Line>;
    std::vector<std::weak_ptr<Line>> active;
    Ticket reserve(uint64_t offset,const std::vector<uint8_t>& memory) {
        auto line=std::make_shared<Line>();
        line->offset=offset&~127ull;
        std::copy_n(memory.data()+line->offset,std::min<uint64_t>(128,memory.size()-line->offset),
                    line->snapshot.begin());
        std::erase_if(active,[](auto& weak){return weak.expired();});
        active.push_back(line);
        return line;
    }
    static bool matches(const Ticket& ticket,uint64_t offset,const std::vector<uint8_t>& memory) {
        if(!ticket || !ticket->valid || ticket->offset!=(offset&~127ull)) return false;
        auto n=std::min<uint64_t>(128,memory.size()-ticket->offset);
        return std::equal(ticket->snapshot.begin(),ticket->snapshot.begin()+n,memory.data()+ticket->offset);
    }
    void invalidate(uint64_t offset,uint64_t n) {
        if(!n || active.empty()) return;
        std::erase_if(active,[&](auto& weak) {
            auto line=weak.lock();
            if(!line) return true;
            if(offset<line->offset+128 && line->offset<offset+n) line->valid=false;
            return !line->valid;
        });
    }
};
}
