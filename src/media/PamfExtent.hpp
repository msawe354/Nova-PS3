#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace nova::media {
// Standard, unprotected 0041 prefix only. No track tables or payload reads.
// A zero caller-supplied size means "not known" for the guest size query.
enum class PamfExtentStatus { Ok, Type, Version, Size };
struct PamfExtent { uint64_t offset{}, bytes{}; };
inline PamfExtentStatus pamf_extent(std::span<const uint8_t,16> h,uint64_t known_size,PamfExtent& out) {
    auto be=[&](std::size_t n) {
        return (uint32_t(h[n])<<24)|(uint32_t(h[n+1])<<16)|(uint32_t(h[n+2])<<8)|h[n+3];
    };
    if(be(0)!=0x50414d46) return PamfExtentStatus::Type;
    if(be(4)!=0x30303431) return PamfExtentStatus::Version;
    constexpr uint64_t sector_bytes=2048;
    const uint64_t offset=be(8)*sector_bytes,data=be(12)*sector_bytes;
    if(!offset || (known_size && known_size!=offset+data)) return PamfExtentStatus::Size;
    out={offset,data};
    return PamfExtentStatus::Ok;
}
}
