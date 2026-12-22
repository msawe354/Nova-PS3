#include "media/VideoDecoder.hpp"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
#include <libavutil/buffer.h>
}
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

namespace nova::media {
namespace {
constexpr int64_t max_pixels = 4096LL * 2304;
constexpr size_t max_packet = 16 * 1024 * 1024;

template<class T, void (*Free)(T**)>
struct AvFree { void operator()(T* p) const { Free(&p); } };
template<class T, void (*Free)(T**)>
using AvPtr = std::unique_ptr<T, AvFree<T, Free>>;

void check(int rc, const char* action) {
    if(rc >= 0) return;
    char error[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(rc, error, sizeof(error));
    throw std::runtime_error(std::string(action) + ": " + error);
}
int64_t stamp(const std::optional<uint64_t>& t) {
    if(t && *t >= (uint64_t{1} << 33)) throw std::invalid_argument("invalid MPEG timestamp");
    return t ? static_cast<int64_t>(*t) : AV_NOPTS_VALUE;
}
Yuv420Picture copy_picture(const AVFrame& frame) {
    if(frame.format != AV_PIX_FMT_YUV420P)
        throw std::runtime_error("unsupported MPEG output: expected 8-bit YUV420p");
    if((frame.flags & AV_FRAME_FLAG_CORRUPT) || frame.decode_error_flags)
        throw std::runtime_error("corrupt MPEG picture");
    const int w = frame.width, h = frame.height;
    if(w <= 0 || h <= 0 || int64_t(w) * h > max_pixels)
        throw std::runtime_error("invalid MPEG picture dimensions");
    Yuv420Picture out{w, h, {}, {}, frame.color_range == AVCOL_RANGE_JPEG, {}};
#ifdef AV_CODEC_FLAG_COPY_OPAQUE
    if(frame.opaque_ref) {
        uint64_t tag;
        if(frame.opaque_ref->size != sizeof(tag)) throw std::runtime_error("invalid MPEG picture tag");
        std::memcpy(&tag, frame.opaque_ref->data, sizeof(tag));
        out.user_data = tag;
    }
#endif
    if(frame.pts != AV_NOPTS_VALUE) out.pts = static_cast<uint64_t>(frame.pts);
    const int cw = (w + 1) / 2, ch = (h + 1) / 2;
    out.samples.resize(size_t(w) * h + 2 * size_t(cw) * ch);
    size_t dst = 0;
    for(int plane = 0; plane < 3; ++plane) {
        const int rows = plane ? ch : h, cols = plane ? cw : w;
        const int64_t stride = frame.linesize[plane];
        if(!frame.data[plane] || (stride < cols && stride > -cols))
            throw std::runtime_error("invalid MPEG picture stride");
        for(int y = 0; y < rows; ++y) {
            std::memcpy(out.samples.data() + dst, frame.data[plane] + y * stride, cols);
            dst += cols;
        }
    }
    return out;
}
}

struct VideoDecoder::Impl {
    AvPtr<AVCodecContext, avcodec_free_context> ctx;
    AvPtr<AVFrame, av_frame_free> frame{av_frame_alloc()};
    AvPtr<AVPacket, av_packet_free> packet{av_packet_alloc()};
    Output output;
    bool closed{};

    explicit Impl(VideoCodec format, Output sink) : output(std::move(sink)) {
        if(!output) throw std::invalid_argument("missing MPEG picture sink");
        AVCodecID id;
        switch(format) {
        case VideoCodec::Mpeg2: id = AV_CODEC_ID_MPEG2VIDEO; break;
        case VideoCodec::AvcAnnexB: id = AV_CODEC_ID_H264; break;
        default: throw std::invalid_argument("unsupported host video codec");
        }
        const AVCodec* codec = avcodec_find_decoder(id);
        if(!codec) throw std::runtime_error("FFmpeg decoder unavailable for selected video codec");
        ctx.reset(avcodec_alloc_context3(codec));
        if(!ctx || !frame || !packet) throw std::bad_alloc();
        ctx->pkt_timebase = {1, 90000};
        ctx->max_pixels = max_pixels;
        ctx->thread_count = 1;
#ifdef AV_CODEC_FLAG_COPY_OPAQUE
        ctx->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
#endif
        ctx->err_recognition = AV_EF_EXPLODE;
        check(avcodec_open2(ctx.get(), codec, nullptr), "open video decoder");
    }
    void receive(bool draining) {
        while(true) {
            int rc = avcodec_receive_frame(ctx.get(), frame.get());
            if((!draining && rc == AVERROR(EAGAIN)) || (draining && rc == AVERROR_EOF)) return;
            check(rc, "receive video picture");
            auto picture = copy_picture(*frame);
            av_frame_unref(frame.get());
            output(std::move(picture));
        }
    }
};
VideoDecoder::VideoDecoder(VideoCodec codec, Output output) : impl_(std::make_unique<Impl>(codec,std::move(output))) {}
VideoDecoder::~VideoDecoder() = default;
bool VideoDecoder::available(VideoCodec codec) noexcept {
    switch(codec) {
    case VideoCodec::Mpeg2:return avcodec_find_decoder(AV_CODEC_ID_MPEG2VIDEO)!=nullptr;
    case VideoCodec::AvcAnnexB:return avcodec_find_decoder(AV_CODEC_ID_H264)!=nullptr;
    }
    return false;
}
bool VideoDecoder::supports_user_data() noexcept {
#ifdef AV_CODEC_FLAG_COPY_OPAQUE
    return true;
#else
    return false;
#endif
}
void VideoDecoder::push(const VideoAccessUnit& unit, std::optional<uint64_t> user_data) {
    auto& d = *impl_;
    if(d.closed) throw std::logic_error("closed video sequence");
    if(unit.bytes.empty() || unit.bytes.size() > max_packet)
        throw std::invalid_argument("invalid video access-unit size");
    const auto pts = stamp(unit.pts), dts = stamp(unit.dts);
    // av_new_packet provides the mandatory zero padding after the coded data.
    check(av_new_packet(d.packet.get(), static_cast<int>(unit.bytes.size())), "allocate MPEG packet");
    std::memcpy(d.packet->data, unit.bytes.data(), unit.bytes.size());
    d.packet->pts = pts;
    d.packet->dts = dts;
    if(user_data) {
#ifdef AV_CODEC_FLAG_COPY_OPAQUE
        // Attach to a ref-counted packet, never to a frame in submission order:
        // MPEG reference pictures can be held past later B pictures and EOS.
        d.packet->opaque_ref = av_buffer_alloc(sizeof(uint64_t));
        if(!d.packet->opaque_ref) throw std::bad_alloc();
        std::memcpy(d.packet->opaque_ref->data, &*user_data, sizeof(uint64_t));
#else
        throw std::runtime_error("this FFmpeg build cannot propagate MPEG picture tags");
#endif
    }
    int sent = avcodec_send_packet(d.ctx.get(), d.packet.get());
    av_packet_unref(d.packet.get());
    check(sent, "submit video access unit");
    d.receive(false); // Fully consume available output before the next send.
}
void VideoDecoder::finish() {
    auto& d = *impl_;
    if(d.closed) throw std::logic_error("closed video sequence");
    d.closed = true;
    check(avcodec_send_packet(d.ctx.get(), nullptr), "end video sequence");
    d.receive(true);
}
}
