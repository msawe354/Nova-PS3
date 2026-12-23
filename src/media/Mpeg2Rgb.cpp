#include "media/Mpeg2Rgb.hpp"
extern "C" {
#include <libavutil/frame.h>
#include <libswscale/swscale.h>
}
#include <cstring>
#include <memory>
#include <stdexcept>

namespace nova::media {
namespace {
struct FreeFrame { void operator()(AVFrame* f) const { av_frame_free(&f); } };
using Frame = std::unique_ptr<AVFrame, FreeFrame>;
Frame storage(int w, int h, AVPixelFormat format) {
    Frame frame(av_frame_alloc());
    if(!frame) throw std::bad_alloc();
    frame->width = w;
    frame->height = h;
    frame->format = format;
    if(av_frame_get_buffer(frame.get(), 32) < 0) throw std::runtime_error("cannot allocate color plane");
    return frame;
}
}
std::vector<uint8_t> pack_vdec_picture(const Yuv420Picture& picture, PackedVideoFormat output, bool bt709, uint8_t alpha) {
    const int w = picture.width, h = picture.height;
    if(w <= 0 || h <= 0 || int64_t(w) * h > 4096LL * 2304 ||
       picture.samples.size() != size_t(w)*h + 2*size_t((w+1)/2)*((h+1)/2))
        throw std::invalid_argument("invalid YUV420p picture");
    const bool uyvy=output==PackedVideoFormat::Uyvy,rgba=output==PackedVideoFormat::Rgba;
    if(uyvy && w%2)throw std::invalid_argument("packed UYVY requires complete pairs of pixels");
    const auto format=uyvy?AV_PIX_FMT_UYVY422:rgba?AV_PIX_FMT_RGBA:AV_PIX_FMT_ARGB;
    const size_t row_bytes=size_t(w)*(uyvy?2:4);
    auto src = storage(w, h, AV_PIX_FMT_YUV420P);
    auto dst = storage(w, h, format);
    // Feed the converter padded, aligned rows, not the compact buffer's end.
    size_t offset = 0;
    for(int p = 0; p < 3; ++p) {
        const int cols = p ? (w+1)/2 : w, rows = p ? (h+1)/2 : h;
        for(int y = 0; y < rows; ++y) {
            std::memcpy(src->data[p] + int64_t(y)*src->linesize[p], picture.samples.data()+offset, cols);
            offset += cols;
        }
    }
    using Context = std::unique_ptr<SwsContext, decltype(&sws_freeContext)>;
    Context sws(sws_getContext(w, h, AV_PIX_FMT_YUV420P, w, h, format,
        SWS_BILINEAR|SWS_ACCURATE_RND, nullptr, nullptr, nullptr), sws_freeContext);
    if(!sws) throw std::runtime_error("cannot create MPEG color converter");
    const auto* matrix = sws_getCoefficients(bt709 ? SWS_CS_ITU709 : SWS_CS_ITU601);
    if(sws_setColorspaceDetails(sws.get(), matrix, picture.full_range, matrix, uyvy?picture.full_range:1, 0, 65536, 65536) < 0 ||
       sws_scale(sws.get(), src->data, src->linesize, 0, h, dst->data, dst->linesize) != h)
        throw std::runtime_error("MPEG color conversion failed");
    std::vector<uint8_t> out(row_bytes*h);
    for(int y = 0; y < h; ++y) {
        auto* row = out.data() + size_t(y)*row_bytes;
        std::memcpy(row, dst->data[0] + int64_t(y)*dst->linesize[0], row_bytes);
        if(!uyvy) for(int x = 0; x < w; ++x) row[size_t(x)*4+(rgba?3:0)] = alpha;
    }
    return out;
}
}
