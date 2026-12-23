#pragma once
#include "hle/media/HostVideoModule.hpp"
#include "media/VideoDecoder.hpp"
#include <deque>

namespace nova {struct Ppu;}
namespace nova::media {
struct GuestVdecService;
enum class Mpeg2OpenLevel : uint32_t { Main=1, High=3 };
class NativeVdecSession {
public:
    enum class Status { Ok, Argument, Sequence, Busy, Empty, DecodeError };
    enum class Event { AuDone, Picture, SequenceDone, Error };
    explicit NativeVdecSession(VideoCodec codec,std::optional<Mpeg2OpenLevel> level={})
        :codec_(codec),mpeg_level_(level) {}
    NativeVdecSession(const NativeVdecSession&)=delete;
    NativeVdecSession& operator=(const NativeVdecSession&)=delete;
    Status start();
    Status decode(const Ppu& guest,uint64_t descriptor);
    Status end();
    Status picture(Ppu& guest,uint64_t format,uint64_t dest);
    const Yuv420Picture* peek() const {return frames_.empty()?nullptr:&frames_.front();}
    std::optional<Event> pop_event();
    bool has_events() const {return !events_.empty();}
    bool can_close() const {return phase_!=Phase::Running && events_.empty() && (frames_.empty() || phase_==Phase::Failed);}
    size_t pending() const{return frames_.size();}
private:
    enum class Phase {Idle, Running, Drained, Failed};
    void output(Yuv420Picture frame);
    Status failure();
    VideoCodec codec_;
    std::optional<Mpeg2OpenLevel> mpeg_level_;
    std::unique_ptr<VideoDecoder> decoder_;
    Phase phase_=Phase::Idle;
    std::deque<Yuv420Picture> frames_;
    std::deque<Event> events_;
    size_t bytes_{};
};
class NativeVideoModule final:public HostVideoModule {
public:
    explicit NativeVideoModule(VideoCodec codec);
    mutable std::shared_ptr<GuestVdecService> guest;
    bool has_guest_clients() const noexcept override {return bool(guest);}
    std::unique_ptr<NativeVdecSession> open(std::optional<Mpeg2OpenLevel> level={}) const {
        return std::make_unique<NativeVdecSession>(codec_,level);
    }
private:
    VideoCodec codec_;
};
std::shared_ptr<const NativeVideoModule> native_vdec_module(const Ppu&,VideoCodec);
}
