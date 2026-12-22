#include "audio/AudioSink.hpp"
#include <SDL.h>
#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>

namespace nova {
namespace {
unsigned queue_limit() {
    constexpr unsigned default_blocks=12;
    const char* text=std::getenv("NOVA_SDL_QUEUE_BLOCKS");
    if(!text) return default_blocks;
    unsigned n=0;
    std::string_view in(text);
    auto result=std::from_chars(in.data(),in.data()+in.size(),n);
    if(result.ec!=std::errc{} || result.ptr!=in.data()+in.size() || n<2 || n>48)
        throw std::runtime_error("NOVA_SDL_QUEUE_BLOCKS must be 2..48");
    return n;
}
[[noreturn]] void fail(const char* action) {
    throw std::runtime_error(std::string(action)+": "+SDL_GetError());
}
struct AudioSubsystem {
    AudioSubsystem() { if(SDL_InitSubSystem(SDL_INIT_AUDIO)!=0) fail("SDL audio initialization"); }
    ~AudioSubsystem() { SDL_QuitSubSystem(SDL_INIT_AUDIO); }
};
struct QueuedSink final : AudioSink {
    const unsigned limit=queue_limit()*sizeof(StereoBlock);
    AudioSubsystem subsystem;
    SDL_AudioDeviceID device{};
    bool started{};
    AudioQueueStats stats{};
    QueuedSink() {
        SDL_AudioSpec wanted{},spec{};
        wanted.freq=48000; wanted.channels=2; wanted.format=AUDIO_S16SYS; wanted.samples=256;
        const char* name=std::getenv("NOVA_SDL_AUDIO_DEVICE");
        device=SDL_OpenAudioDevice(name && *name ? name : nullptr,0,&wanted,&spec,0);
        if(!device) fail("SDL open stereo output");
        if(spec.freq!=wanted.freq || spec.channels!=wanted.channels || spec.format!=wanted.format) {
            SDL_CloseAudioDevice(device);
            throw std::runtime_error("SDL did not provide 48 kHz S16 stereo");
        }
    }
    void submit(const StereoBlock& block) override {
        // Audio consumption can only reduce the queue between these calls.
        // Never block the guest scheduler or queue more than the chosen cap.
        if(SDL_GetQueuedAudioSize(device)>limit-sizeof(block)) {++stats.dropped;return;}
        if(SDL_QueueAudio(device,block.data(),sizeof(block))!=0) fail("SDL queue stereo output");
        ++stats.accepted;
        stats.peak_bytes=std::max(stats.peak_bytes,uint32_t(SDL_GetQueuedAudioSize(device)));
        if(!started) {SDL_PauseAudioDevice(device,0);started=true;}
    }
    std::optional<AudioQueueStats> queue_stats() const override {return stats;}
    ~QueuedSink() override {SDL_CloseAudioDevice(device);}
};
}
std::shared_ptr<AudioSink> sdl_audio_sink() {return std::make_shared<QueuedSink>();}
}
