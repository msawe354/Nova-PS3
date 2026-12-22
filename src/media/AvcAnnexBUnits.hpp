#pragma once
#include "media/MpegProgramStream.hpp"
#include "media/VideoAccessUnit.hpp"
#include <memory>

namespace nova::media {
// Incremental raw Annex B elementary stream; no avcC/MP4 or container
// timestamps. The parser owns its temporary storage; returned AUs are owned.
class AvcAnnexBUnits {
public:
    explicit AvcAnnexBUnits(MpegProgramStream::Read read);
    ~AvcAnnexBUnits();
    std::optional<VideoAccessUnit> next(); // Discard the reader after any exception.
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
