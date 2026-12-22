#include "media/AvcPesUnits.hpp"
#include <algorithm>
#include <deque>
#include <limits>
#include <stdexcept>

namespace nova::media {
struct AvcPesUnits::Impl {
    struct Clock {uint64_t lo,hi;std::optional<uint64_t> pts,dts;};
    MpegProgramStream& stream;
    uint8_t id;
    std::deque<Clock> clocks;
    std::optional<VideoPes> pes;
    size_t at{};
    uint64_t loaded{},emitted{};
    AvcAnnexBUnits raw;
    Impl(MpegProgramStream& s,uint8_t stream_id):stream(s),id(stream_id),raw([this](auto dst){return read(dst);}) {
        if(id<0xe0 || id>0xef) throw std::invalid_argument("invalid AVC video PES id");
    }
    size_t read(std::span<uint8_t> dst) {
        while(!pes || at==pes->bytes.size()) {
            pes=stream.next_video();at=0;
            if(!pes) return 0;
            if(pes->stream_id!=id) {pes.reset();continue;}
            if(pes->bytes.size()>std::numeric_limits<uint64_t>::max()-loaded)
                throw std::runtime_error("AVC elementary offset overflow");
            const uint64_t end=loaded+pes->bytes.size();
            if(pes->pts || pes->dts) {
                // Raw parser lookahead is bounded in bytes; bound adversarially
                // dense clock labels independently of the compressed AU limit.
                if(end==loaded || clocks.size()>=8192) throw std::runtime_error("invalid/dense AVC PES clocks");
                clocks.push_back({loaded,end,pes->pts,pes->dts});
            }
            loaded=end;
        }
        const auto n=std::min(dst.size(),pes->bytes.size()-at);
        std::copy_n(pes->bytes.data()+at,n,dst.data());at+=n;return n;
    }
    std::optional<VideoAccessUnit> next() {
        auto au=raw.next();
        if(!au) {
            if(!clocks.empty() || loaded!=emitted) throw std::runtime_error("unmatched AVC PES clocks or payload");
            return {};
        }
        if(!clocks.empty() && clocks.front().hi<=emitted)
            throw std::runtime_error("clocked AVC PES contained no AU start");
        if(!clocks.empty() && clocks.front().lo<=emitted) {
            au->pts=clocks.front().pts;au->dts=clocks.front().dts;clocks.pop_front();
        }
        if(au->bytes.size()>loaded-emitted) throw std::runtime_error("invalid AVC AU offset");
        emitted+=au->bytes.size();return au;
    }
};
AvcPesUnits::AvcPesUnits(MpegProgramStream& stream,uint8_t id):impl_(std::make_unique<Impl>(stream,id)) {}
AvcPesUnits::~AvcPesUnits()=default;
std::optional<VideoAccessUnit> AvcPesUnits::next() {return impl_->next();}
}
