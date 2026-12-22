#pragma once
#include "media/MpegProgramStream.hpp"

namespace nova::media {
// Narrow 0041, single group, one video plus optional 48 kHz stereo 16-bit LPCM, unprotected PAMF subset.
// Exposes only the bounded program-stream payload, never seek-table services.
class PamfProgram {
public:
    enum class Codec { Mpeg2, Avc };
    PamfProgram(MpegProgramStream::Read source, uint64_t file_size);
    Codec codec() const {return codec_;}
    uint8_t video_id() const {return id_;}
    std::optional<uint8_t> lpcm_id() const {return audio_;}
    uint64_t offset() const {return offset_;}
    uint64_t size() const {return size_;}
    std::size_t read(std::span<uint8_t> out);
private:
    MpegProgramStream::Read source_;
    Codec codec_;
    uint8_t id_{};
    std::optional<uint8_t> audio_;
    uint64_t offset_{},size_{},left_{};
};
}
