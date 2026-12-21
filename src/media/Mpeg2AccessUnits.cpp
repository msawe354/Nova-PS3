#include "media/Mpeg2AccessUnits.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace nova::media {
namespace {
constexpr unsigned picture_start=0x00,sequence_header=0xb3,sequence_end=0xb7,group_start=0xb8;
constexpr std::size_t max_picture_bytes=16*1024*1024;
}

Mpeg2AccessUnits::Mpeg2AccessUnits(MpegProgramStream& stream,uint8_t id) : stream_(stream),id_(id) {
    if(id<0xe0 || id>0xef) throw std::invalid_argument("invalid MPEG-2 video stream ID");
}

bool Mpeg2AccessUnits::refill() {
    while(auto packet=stream_.next_video()) {
        if(packet->stream_id!=id_ || packet->bytes.empty()) continue;
        if(packet->bytes.size()>UINT64_MAX-position_)
            throw std::runtime_error("MPEG-2 elementary stream offset overflow");
        if(packet->pts || packet->dts)
            stamps_.push_back({position_,position_+packet->bytes.size(),packet->pts,packet->dts});
        pes_=std::move(packet->bytes);
        cursor_=0;
        return true;
    }
    return false;
}

std::optional<Mpeg2AccessUnit> Mpeg2AccessUnits::scan() {
    const auto byte=pes_[cursor_++];
    window_=(window_<<8)|byte;
    ++position_;
    // Allow a few lookahead bytes for the next start code before splitting.
    if(unit_.bytes.size()==max_picture_bytes+4)
        throw std::runtime_error("MPEG-2 access unit exceeds the byte limit");
    unit_.bytes.push_back(byte);
    if(position_<4) return {};

    const auto code_begin=position_-4;
    // Keep at most the stamps that could still own a split start code.
    while(!stamps_.empty() && stamps_.front().end<=code_begin) stamps_.pop_front();
    if((window_>>8)!=1) return {};

    std::optional<Mpeg2AccessUnit> complete;
    const unsigned code=window_&0xff;
    if(code==picture_start || code==sequence_header || code==group_start) {
        if(!started_) {
            auto padding=std::span(unit_.bytes).first(unit_.bytes.size()-4);
            if(!std::ranges::all_of(padding,[](auto b){return b==0;}))
                throw std::runtime_error("unexpected bytes before first MPEG-2 start code");
            unit_.bytes.erase(unit_.bytes.begin(),unit_.bytes.end()-4);
            started_=true;
        } else if(picture_) {
            if(!slice_) throw std::runtime_error("MPEG-2 picture has no slice");
            // Sequence/GOP headers belong to the next picture, not this one.
            std::vector<uint8_t> prefix(unit_.bytes.end()-4,unit_.bytes.end());
            unit_.bytes.resize(unit_.bytes.size()-4);
            complete=std::move(unit_);
            unit_={{},{},std::move(prefix)};
            picture_=slice_=false;
        }
        if(code==picture_start) {
            picture_=true;
            // A PES timestamp belongs only to the first picture start whose
            // first byte is in that PES, not to a continuation or its GOP.
            if(!stamps_.empty() && stamps_.front().begin<=code_begin) {
                unit_.pts=stamps_.front().pts;unit_.dts=stamps_.front().dts;
                stamps_.pop_front();
            }
        }
    } else if(code>=1 && code<=0xaf) {
        if(!picture_) throw std::runtime_error("MPEG-2 slice without a picture");
        slice_=true;
    } else if(code==sequence_end && !picture_) {
        throw std::runtime_error("MPEG-2 sequence ended without a picture");
    }
    return complete;
}

std::optional<Mpeg2AccessUnit> Mpeg2AccessUnits::next() {
    if(done_) return {};
    for(;;) {
        if(cursor_==pes_.size() && !refill()) break;
        if(auto complete=scan()) return complete;
    }
    done_=true;
    if(!position_) return {};
    if(!picture_ || !slice_ || (position_>=3 && (window_&0xffffff)==1))
        throw std::runtime_error("incomplete final MPEG-2 picture");
    if(unit_.bytes.size()>max_picture_bytes)
        throw std::runtime_error("MPEG-2 access unit exceeds the byte limit");
    return std::move(unit_);
}
}
