#pragma once
#include "media/AvcAnnexBUnits.hpp"

namespace nova::media {
// Select one Annex B stream from ordinary, unprotected MPEG-2 PS. Keep the
// PES clocks only on the first AU whose first byte lies in that PES.
class AvcPesUnits {
public:
    AvcPesUnits(MpegProgramStream& stream,uint8_t stream_id);
    ~AvcPesUnits();
    std::optional<VideoAccessUnit> next(); // discard after errors
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
