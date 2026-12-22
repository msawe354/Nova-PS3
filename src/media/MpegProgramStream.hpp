#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace nova::media {
struct MpegPes {
    uint8_t stream_id;
    std::optional<uint64_t> pts, dts; // Raw 33-bit MPEG timestamps, in 90 kHz ticks.
    std::vector<uint8_t> bytes;
};

using VideoPes=MpegPes;

// Streaming MPEG-2 program-stream subset. Returns PES payloads, not complete
// access units or decoded pictures. Only requested PES types are returned; other data is skipped.
class MpegProgramStream {
public:
    // Return bytes copied (possibly a short read), or zero only for EOF.
    // Input failures should throw. Discard the reader after any exception.
    using Read = std::function<std::size_t(std::span<uint8_t>)>;
    explicit MpegProgramStream(Read read);
    // An end code or EOF at a packet boundary after a pack returns nullopt.
    std::optional<VideoPes> next_video();
    std::optional<MpegPes> next_private1(); // Dedicated pass over private_stream_1.

private:
    std::optional<MpegPes> next(bool private1);
    bool fill(std::span<uint8_t> out, bool eof_allowed=false);
    void skip(unsigned size);
    Read read_;
    bool saw_pack_{}, done_{};
};
}
