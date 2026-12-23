#include "hle/media/NativeVdecSession.hpp"
#include "cpu/ppu/PPU.hpp"
#include "hle/media/VdecMemory.hpp"
#include <stdexcept>

namespace nova::media {
namespace {
constexpr size_t soft_frames=4,hard_frames=32,soft_events=24,hard_events=64;
constexpr size_t hard_bytes=64*1024*1024;
}
NativeVideoModule::NativeVideoModule(VideoCodec codec):codec_(codec) {
    if(!VideoDecoder::available(codec))throw std::runtime_error("native video codec not installed");
}
std::shared_ptr<const NativeVideoModule> native_vdec_module(const Ppu& p,VideoCodec codec) {
    if(codec!=VideoCodec::AvcAnnexB && codec!=VideoCodec::Mpeg2)return {};
    return std::dynamic_pointer_cast<const NativeVideoModule>(p.sysutil.video[codec==VideoCodec::AvcAnnexB]);
}
void NativeVdecSession::output(Yuv420Picture frame) {
    // H.262 table 8-11: never announce HD output from a main-level guest handle.
    if(mpeg_level_) {
        const bool high=*mpeg_level_==Mpeg2OpenLevel::High;
        if(frame.width>(high?1920:720) || frame.height>(high?1088:576))
            throw std::runtime_error("decoded MPEG-2 dimensions exceed guest open level");
    }
    if(frames_.size()>=hard_frames || frame.samples.size()>hard_bytes-bytes_ || events_.size()>=hard_events-1)
        throw std::runtime_error("native video sequence exceeded bounded output storage");
    bytes_+=frame.samples.size();frames_.push_back(std::move(frame));events_.push_back(Event::Picture);
}
NativeVdecSession::Status NativeVdecSession::failure() {
    phase_=Phase::Failed;decoder_.reset();events_.push_back(Event::Error);return Status::DecodeError;
}
NativeVdecSession::Status NativeVdecSession::start() {
    if(phase_==Phase::Running || phase_==Phase::Failed)return Status::Sequence;
    if(!frames_.empty() || !events_.empty())return Status::Busy;
    try {decoder_=std::make_unique<VideoDecoder>(codec_,[this](Yuv420Picture pic){output(std::move(pic));});}
    catch(const std::exception&){return failure();}
    phase_=Phase::Running;return Status::Ok;
}
NativeVdecSession::Status NativeVdecSession::decode(const Ppu& guest,uint64_t desc) {
    if(phase_!=Phase::Running)return Status::Sequence;
    if(frames_.size()>=soft_frames || events_.size()>=soft_events)return Status::Busy;
    VdecGuestAu au;
    try {au=read_vdec_au(guest,desc);}
    catch(const std::out_of_range&){return Status::Argument;}
    catch(const std::invalid_argument&){return Status::Argument;}
    if(au.user_data && !VideoDecoder::supports_user_data())return Status::Argument;
    try {decoder_->push(au.unit,VideoDecoder::supports_user_data()?std::optional(au.user_data):std::nullopt);}
    catch(const std::exception&){return failure();}
    events_.push_back(Event::AuDone);return Status::Ok;
}
NativeVdecSession::Status NativeVdecSession::end() {
    if(phase_!=Phase::Running)return Status::Sequence;
    if(frames_.size()>=soft_frames || events_.size()>=soft_events)return Status::Busy;
    try {decoder_->finish();}
    catch(const std::exception&){return failure();}
    decoder_.reset();events_.push_back(Event::SequenceDone);phase_=Phase::Drained;return Status::Ok;
}
NativeVdecSession::Status NativeVdecSession::picture(Ppu& p,uint64_t fmt,uint64_t dst) {
    // A later AU error stops input, not ownership of pictures already
    // announced by PICOUT. Never manufacture the decoder's delayed frames.
    if(phase_==Phase::Idle || (phase_==Phase::Failed && frames_.empty()))return Status::Sequence;
    if(frames_.empty())return Status::Empty;
    try {write_vdec_picture(p,fmt,dst,frames_.front());}
    catch(const std::out_of_range&){return Status::Argument;}
    catch(const std::invalid_argument&){return Status::Argument;}
    bytes_-=frames_.front().samples.size();frames_.pop_front();return Status::Ok;
}
std::optional<NativeVdecSession::Event> NativeVdecSession::pop_event() {
    if(events_.empty())return {};
    const auto e=events_.front();events_.pop_front();return e;
}
}
