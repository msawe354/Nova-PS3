#pragma once
#include "hle/media/HostVideoModule.hpp"
#include "media/VideoDecoder.hpp"
#include <deque>

namespace nova {struct Ppu;}
namespace nova::media {
class NativeVdecSession {
public:
    enum class Status { Ok, Argument, Sequence, Busy, Empty, DecodeError };
    enum class Event { AuDone, Picture, SequenceDone, Error };
    explicit NativeVdecSession(VideoCodec codec):codec_(codec) {}
    NativeVdecSession(const NativeVdecSession&)=delete;
    NativeVdecSession& operator=(const NativeVdecSession&)=delete;
    Status start();
    Status decode(const Ppu& guest,uint64_t descriptor);
    Status end();
    Status picture(Ppu& guest,uint64_t format,uint64_t dest);
    const Yuv420Picture* peek() const {return frames_.empty()?nullptr:&frames_.front();}
    std::optional<Event> pop_event();
    size_t pending() const{return frames_.size();}
private:
    enum class Phase {Idle, Running, Drained, Failed};
    void output(Yuv420Picture frame);
    Status failure();
    VideoCodec codec_;
    std::unique_ptr<VideoDecoder> decoder_;
    Phase phase_=Phase::Idle;
    std::deque<Yuv420Picture> frames_;
    std::deque<Event> events_;
    size_t bytes_{};
};
class NativeVideoModule final:public HostVideoModule {
public:
    explicit NativeVideoModule(VideoCodec codec);
    std::unique_ptr<NativeVdecSession> open() const {return std::make_unique<NativeVdecSession>(codec_);}
private:
    VideoCodec codec_;
};
std::shared_ptr<const NativeVideoModule> native_vdec_module(const Ppu&,VideoCodec);
}
