#include "hle/media/VdecMemory.hpp"
#include "memory/GuestSpan.hpp"
#include "media/Mpeg2Rgb.hpp"
#include <array>
#include <cstring>
#include <stdexcept>

namespace nova::media {
namespace {
template<size_t N> std::array<uint8_t, N> descriptor(const Ppu& p, uint64_t address, unsigned align) {
    if(address % align) throw std::invalid_argument("misaligned vdec descriptor");
    GuestSpan<MemoryManager::Read> source(p, address, N);
    std::array<uint8_t, N> result;
    size_t offset = 0;
    source.read(p, [&](auto part) {
        std::memcpy(result.data() + offset, part.data(), part.size());
        offset += part.size();
    });
    return result;
}
uint32_t word(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
uint64_t wide(const uint8_t* p) {
    return uint64_t(word(p)) << 32 | word(p + 4);
}
std::optional<uint64_t> timestamp(const uint8_t* p) {
    // PSL1GHT vdecTS stores two BE words LOW first, unlike a BE u64.
    const uint32_t lo=word(p),hi=word(p+4);
    if(lo==UINT32_MAX && hi==UINT32_MAX)return {};
    if(hi>1)throw std::invalid_argument("vdec timestamp exceeds 33-bit MPEG clock");
    return (uint64_t(hi)<<32)|lo;
}
}
VdecGuestAu read_vdec_au(const Ppu& p, uint64_t address) {
    auto raw = descriptor<40>(p, address, 8);
    const uint32_t ptr = word(raw.data()), bytes = word(raw.data() + 4);
    if(!bytes || bytes > 16 * 1024 * 1024)
        throw std::invalid_argument("invalid vdec compressed picture size");
    const auto pts=timestamp(raw.data()+8), dts=timestamp(raw.data()+16);
    if(wide(raw.data() + 32)) throw std::invalid_argument("unsupported vdec codec-specific data");
    GuestSpan<MemoryManager::Read> source(p, ptr, bytes);
    VdecGuestAu result{{pts, dts, {}}, wide(raw.data() + 24)};
    result.unit.bytes.reserve(bytes);
    source.read(p, [&](auto part) {
        result.unit.bytes.insert(result.unit.bytes.end(), part.begin(), part.end());
    });
    return result;
}
void write_vdec_picture(Ppu& p, uint64_t format, uint64_t buffer, const Yuv420Picture& pic) {
    // Only advertise the DMA-aligned picture buffers exercised by the open
    // PSL1GHT hardware sample. This adapter does not invent a guest error code.
    if(buffer % 128) throw std::invalid_argument("vdec output requires 128-byte alignment");
    if(!format) throw std::invalid_argument("missing vdec picture format");
    const auto raw = descriptor<12>(p, format, 4);
    const auto type = word(raw.data()), matrix = word(raw.data() + 4);
    if(type > 3 || matrix > 1)
        throw std::invalid_argument("unsupported vdec picture format or color matrix");
    if(pic.width <= 0 || pic.height <= 0 || int64_t(pic.width) * pic.height > 4096LL * 2304)
        throw std::invalid_argument("invalid decoded picture dimensions");
    const size_t expected = size_t(pic.width) * pic.height
        + 2 * size_t((pic.width + 1) / 2) * ((pic.height + 1) / 2);
    if(type==2 && pic.width%2)throw std::invalid_argument("unsupported odd-width packed UYVY");
    if(pic.samples.size() != expected) throw std::invalid_argument("incomplete decoded picture");
    // GetPicture(format, nullptr) explicitly releases this queued real picture.
    // The session dequeues it after this returns; no output address is touched.
    if(!buffer)return;
    GuestSpan<MemoryManager::Write> target(p, buffer, type == 3 ? expected : size_t(pic.width)*pic.height*(type==2?2:4));
    std::vector<uint8_t> converted;
    std::span<const uint8_t> source(pic.samples);
    if(type != 3) {
        const auto kind=type==2?PackedVideoFormat::Uyvy:type==1?PackedVideoFormat::Rgba:PackedVideoFormat::Argb;
        converted=pack_vdec_picture(pic,kind,matrix==1,raw[8]);
        source = converted;
    }
    size_t offset = 0;
    target.write(p, [&](auto part) {
        std::memcpy(part.data(), source.data() + offset, part.size());
        offset += part.size();
        return true;
    });
}
}
