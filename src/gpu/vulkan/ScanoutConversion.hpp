#pragma once
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>

namespace nova::rsx {
// The caller validates nonzero extents and storage before mapping the upload
// buffer. Guest ARGB bytes become opaque BGRA for the Win32 swapchain.
inline void convert_scanout(std::span<const uint8_t> src, unsigned w, unsigned h,
                            uint8_t* dst, unsigned out_w, unsigned out_h) noexcept {
    if(w==out_w && h==out_h) {
        constexpr uint32_t alpha=std::endian::native==std::endian::little?0xff000000u:0xffu;
        for(unsigned i=0;i<w*h;++i) {
            uint32_t word;
            std::memcpy(&word,src.data()+4*i,4);
            word=std::byteswap(word)|alpha;
            std::memcpy(dst+4*i,&word,4);
        }
        return;
    }
    for(unsigned y=0;y<out_h;++y) {
        auto row=src.data()+4*w*(y*h/out_h);
        for(unsigned x=0;x<out_w;++x) {
            auto pixel=row+4*(x*w/out_w);
            *dst++=pixel[3];*dst++=pixel[2];*dst++=pixel[1];*dst++=255;
        }
    }
}
}
