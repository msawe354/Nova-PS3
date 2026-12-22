#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
namespace nova {
using StereoBlock=std::array<int16_t,512>;
struct AudioQueueStats {uint64_t accepted{},dropped{};uint32_t peak_bytes{};};
struct AudioSink {
    virtual ~AudioSink()=default;
    virtual void submit(const StereoBlock& samples)=0;
    // Called only for an explicit guest quit after all output ports stopped.
    // A backend may briefly release already accepted output; aborts never wait.
    virtual void finish_stopped_output() {}
    // Snapshot for backends that can observe their own queue, on the producer thread.
    virtual std::optional<AudioQueueStats> queue_stats() const {return {};}
};
std::shared_ptr<AudioSink> host_audio_sink();
}
