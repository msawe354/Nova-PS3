#include "media/VideoDecoder.hpp"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
#include <libavutil/buffer.h>
#include <libavutil/mem.h>
}
#include <array>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <span>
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
// Recognize initial Annex B packets containing *only* parameter sets. Leave
// mixed SPS/PPS+VCL packets on the ordinary strict picture-decoding path.
bool only_avc_parameters(std::span<const uint8_t> data) {
    unsigned zeros=0;bool have_nal=false;
    for(size_t i=0;i<data.size();++i) {
        const uint8_t b=data[i];
        if(!b){++zeros;continue;}
        if(b==1 && zeros>=2) {
            if(++i==data.size())throw std::invalid_argument("empty AVC NAL unit");
            const unsigned h=data[i],type=h&31;
            if(type!=7 && type!=8)return false;
            if((h&128) || !(h&0x60) || i+1==data.size())
                throw std::invalid_argument("invalid AVC parameter NAL header");
            have_nal=true;
        } else if(!have_nal)return false;
        zeros=0;
    }
    return have_nal;
}
// Sent only on complete picture AUs. All 64 bits of user_data are legal;
// timestamps use an out-of-domain sentinel (raw MPEG clocks are 33-bit).
#ifdef AV_CODEC_FLAG_COPY_OPAQUE
using AuOrigin=std::array<uint64_t,4>; // original PTS, DTS, tag, tag-present
std::optional<uint64_t> origin_clock(uint64_t t) {
    return t==UINT64_MAX?std::nullopt:std::optional(t);
}
#endif
Yuv420Picture copy_picture(const AVFrame& frame) {
    if(frame.format != AV_PIX_FMT_YUV420P)
        throw std::runtime_error("unsupported MPEG output: expected 8-bit YUV420p");
    if((frame.flags & AV_FRAME_FLAG_CORRUPT) || frame.decode_error_flags)
        throw std::runtime_error("corrupt MPEG picture");
    const int w = frame.width, h = frame.height;
    if(w <= 0 || h <= 0 || int64_t(w) * h > max_pixels)
        throw std::runtime_error("invalid MPEG picture dimensions");
    Yuv420Picture out{w, h, {}, {}, frame.color_range == AVCOL_RANGE_JPEG, {}, {}};
#ifdef AV_CODEC_FLAG_COPY_OPAQUE
    if(frame.opaque_ref) {
        AuOrigin origin;
        if(frame.opaque_ref->size != sizeof(origin)) throw std::runtime_error("invalid video AU origin");
        std::memcpy(origin.data(),frame.opaque_ref->data,sizeof(origin));
        out.source_clocks=SourceClocks{origin_clock(origin[0]),origin_clock(origin[1])};
        if(origin[3])out.user_data=origin[2];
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
    const AVCodec* codec{};
    bool closed{},at_start=true;
    unsigned setup_packets=0;

    explicit Impl(VideoCodec format, Output sink) : output(std::move(sink)) {
        if(!output) throw std::invalid_argument("missing MPEG picture sink");
        AVCodecID id;
        switch(format) {
        case VideoCodec::Mpeg2: id = AV_CODEC_ID_MPEG2VIDEO; break;
        case VideoCodec::AvcAnnexB: id = AV_CODEC_ID_H264; break;
        default: throw std::invalid_argument("unsupported host video codec");
        }
        codec = avcodec_find_decoder(id);
        if(!codec) throw std::runtime_error("FFmpeg decoder unavailable for selected video codec");
        if(!frame || !packet) throw std::bad_alloc();
        open({});
    }
    void open(std::span<const uint8_t> setup) {
        AvPtr<AVCodecContext,avcodec_free_context> next(avcodec_alloc_context3(codec));
        if(!next)throw std::bad_alloc();
        if(!setup.empty()) {
            // The existing decoder is still pristine: no picture submission to
            // it has occurred. Keep earlier bootstrap SPS/PPS (e.g. two calls)
            // and let libavcodec parse the complete configuration on open.
            const size_t old=ctx?size_t(ctx->extradata_size):0;
            constexpr size_t limit=256*1024;
            if(setup_packets>=32 || old>limit || setup.size()>limit-old)
                throw std::invalid_argument("AVC initialization data exceeds limit");
            const size_t size=old+setup.size();
            next->extradata=static_cast<uint8_t*>(av_mallocz(size+AV_INPUT_BUFFER_PADDING_SIZE));
            if(!next->extradata)throw std::bad_alloc();
            if(old)std::memcpy(next->extradata,ctx->extradata,old);
            std::memcpy(next->extradata+old,setup.data(),setup.size());
            next->extradata_size=int(size);
        }
        next->pkt_timebase = {1, 90000};
        next->max_pixels = max_pixels;
        next->thread_count = 1;
#ifdef AV_CODEC_FLAG_COPY_OPAQUE
        next->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
#endif
        next->err_recognition = AV_EF_EXPLODE;
        check(avcodec_open2(next.get(), codec, nullptr), "open video decoder");
        ctx=std::move(next);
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
    if(d.at_start && d.codec->id==AV_CODEC_ID_H264 && only_avc_parameters(unit.bytes)) {
        d.open(unit.bytes);++d.setup_packets;
        return; // Real configuration, not a picture; do not reuse its PTS or opaque tag.
    }
    d.at_start=false;
    // av_new_packet provides the mandatory zero padding after the coded data.
    check(av_new_packet(d.packet.get(), static_cast<int>(unit.bytes.size())), "allocate MPEG packet");
    std::memcpy(d.packet->data, unit.bytes.data(), unit.bytes.size());
    d.packet->pts = pts;
    d.packet->dts = dts;
#ifdef AV_CODEC_FLAG_COPY_OPAQUE
    // FFmpeg retains this reference through B-picture reordering/delayed drain.
    // AVFrame::pkt_dts is not a reliable way to find an output's original AU.
    const AuOrigin origin{unit.pts.value_or(UINT64_MAX),unit.dts.value_or(UINT64_MAX),
                          user_data.value_or(0),uint64_t(user_data.has_value())};
    d.packet->opaque_ref=av_buffer_alloc(sizeof(origin));
    if(!d.packet->opaque_ref) throw std::bad_alloc();
    std::memcpy(d.packet->opaque_ref->data,origin.data(),sizeof(origin));
#else
    if(user_data)throw std::runtime_error("this FFmpeg build cannot propagate MPEG picture tags");
#endif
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
