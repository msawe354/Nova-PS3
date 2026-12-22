#include "media/AvcAnnexBUnits.hpp"
extern "C" {
#include <libavcodec/avcodec.h>
}
#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace nova::media {
namespace {
constexpr size_t chunk=4096,max_au=16*1024*1024;
struct FreeCodec {void operator()(AVCodecContext* p) const {avcodec_free_context(&p);}};
}
struct AvcAnnexBUnits::Impl {
    MpegProgramStream::Read read;
    std::unique_ptr<AVCodecParserContext,decltype(&av_parser_close)> parser{av_parser_init(AV_CODEC_ID_H264),av_parser_close};
    std::unique_ptr<AVCodecContext,FreeCodec> ctx{avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_H264))};
    std::array<uint8_t,chunk+AV_INPUT_BUFFER_PADDING_SIZE> input{};
    size_t cur{},end{},pending{};
    bool eof{},done{};
    explicit Impl(MpegProgramStream::Read fn):read(std::move(fn)) {
        if(!read) throw std::invalid_argument("missing AVC elementary stream source");
        if(!parser || !ctx) throw std::runtime_error("FFmpeg AVC parser unavailable");
        ctx->codec_id=AV_CODEC_ID_H264;
    }
};
AvcAnnexBUnits::AvcAnnexBUnits(MpegProgramStream::Read read):impl_(std::make_unique<Impl>(std::move(read))) {}
AvcAnnexBUnits::~AvcAnnexBUnits()=default;
std::optional<VideoAccessUnit> AvcAnnexBUnits::next() {
    auto& s=*impl_;
    while(!s.done) {
        if(s.cur==s.end && !s.eof) {
            s.cur=0;
            s.end=s.read(std::span(s.input).first(chunk));
            if(s.end>chunk) throw std::runtime_error("invalid AVC source byte count");
            // FFmpeg requires padding at the end of *each* input region, even
            // when the new read is shorter than the previous one.
            std::fill_n(s.input.data()+s.end,AV_INPUT_BUFFER_PADDING_SIZE,0);
            s.eof=!s.end;
        }
        const auto left=s.end-s.cur;
        uint8_t* data=nullptr;
        int bytes=0;
        const int used=av_parser_parse2(s.parser.get(),s.ctx.get(),&data,&bytes,
            left?s.input.data()+s.cur:nullptr,int(left),AV_NOPTS_VALUE,AV_NOPTS_VALUE,-1);
        if(used<0 || size_t(used)>left || bytes<0 || (bytes && !data))
            throw std::runtime_error("AVC parser failed");
        s.cur+=size_t(used);
        s.pending+=size_t(used);
        // Permit one bounded read of lookahead for a split delimiter.
        if(s.pending>max_au+chunk || size_t(bytes)>max_au)
            throw std::runtime_error("AVC access unit exceeds the byte limit");
        if(bytes) {
            if(size_t(bytes)>s.pending) throw std::runtime_error("invalid AVC parser output length");
            s.pending-=size_t(bytes);
            return VideoAccessUnit{{},{},std::vector<uint8_t>(data,data+bytes)};
        }
        if(s.eof) {
            if(s.pending) throw std::runtime_error("incomplete final AVC access unit");
            s.done=true;
        } else if(!used) {
            throw std::runtime_error("AVC parser made no progress");
        }
    }
    return {};
}
}
