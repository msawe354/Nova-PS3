#pragma once
#include "media/MpegProgramStream.hpp"
#include <deque>

namespace nova::media {
struct Mpeg2AccessUnit {
    std::optional<uint64_t> pts,dts; // Raw times, no inference or wrap correction.
    std::vector<uint8_t> bytes;
};

// H.262 picture boundaries for one selected MPEG program-stream video ID.
// Does not parse compressed slices, pair fields, decode or reorder pictures.
class Mpeg2AccessUnits {
public:
    Mpeg2AccessUnits(MpegProgramStream& stream,uint8_t id);
    // Returns units in elementary-stream order. Discard after an input error.
    std::optional<Mpeg2AccessUnit> next();

private:
    struct Stamp {
        uint64_t begin,end;
        std::optional<uint64_t> pts,dts;
    };
    bool refill();
    std::optional<Mpeg2AccessUnit> scan();

    MpegProgramStream& stream_;
    uint8_t id_;
    std::vector<uint8_t> pes_;
    std::size_t cursor_{};
    uint64_t position_{};
    uint32_t window_{};
    Mpeg2AccessUnit unit_;
    std::deque<Stamp> stamps_;
    bool started_{},picture_{},slice_{},done_{};
};
}
