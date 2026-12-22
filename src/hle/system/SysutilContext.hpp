#pragma once
#include "rsx/RSXMemory.hpp"
#include "loader/sfo/SFOMetadata.hpp"
#include "hle/input/PadInput.hpp"
#include "hle/input/KeyboardInput.hpp"
#include <array>
#include <cstdint>
#include <cstddef>
#include <deque>
#include <functional>
#include <span>
#include <memory>
#include <optional>
#include <vector>
namespace nova {
class Bdvd;
struct DiscFileTable;
struct SpursScheduler;
struct SaveSession;
struct Dialog;
struct TrophyDatabase;
struct AudioSink;
struct HostVideoModule;
struct AudioContext {
    std::shared_ptr<AudioSink> sink;
    uint32_t downmix{};
    bool output_configured{};
    struct Port {
        uint32_t base{},channels{},blocks{},bytes{};
        float level{1.f};
        uint64_t started{},consumed{};
        uint32_t index{};
    };
    bool loaded{},initialized{};
    std::array<Port,8> ports{};
};
struct SysutilContext {
    std::shared_ptr<Dialog> dialog;
    std::shared_ptr<SaveSession> saves;
    std::optional<unsigned> process_exit;
    struct Display { uint8_t resolution=2,format=0,aspect=2; uint32_t pitch=5120; } display;
    // Optional frontend receives borrowed, packed guest ARGB on completed flips.
    // It observes scanout; it cannot inject guest frames.
    std::function<void(std::span<const uint8_t>,uint32_t,uint32_t)> present_frame;
    KeyboardSampler keyboard_sampler;
    KeyboardState keyboard;
    PadSampler pad_sampler;
    std::shared_ptr<SdlPadHost> sdl_pads;
    struct PadConnection {bool connected{},keyboard{},changed{};uint32_t source_id{};};
    std::array<PadConnection,7> pad_connections{};
    std::array<uint32_t,7> pad_settings{};
    std::array<std::array<uint32_t,10>,7> pad_samples{};
    bool modules_initialized{};
    bool avconf{};
    bool pamf{}; // Explicit load state of the implemented PAMF metadata subset.
    float gamma=1.f;
    std::array<std::shared_ptr<HostVideoModule>,2> video;
    uint32_t video_serial{};
    bool game{},content_pending{};
    SFOMetadata metadata;
    struct TrophyService {
        std::shared_ptr<TrophyDatabase> db;
        bool loaded{},initialized{};
        std::array<uint32_t,16> handles{};
        uint32_t serial{};
    } trophy;
    struct OfflineNetwork {
        bool loaded{};
        uint32_t pool{},bytes{};
        // One eight-byte errno/h_errno pair in guest work memory per live PPU.
        std::vector<uint32_t> owners;
    } net;
    struct NetworkPlatform {
        bool loaded{};
        uint64_t pool{},bytes{};
    } np;
    bool fs{};
    std::shared_ptr<const Bdvd> disc;
    std::shared_ptr<DiscFileTable> files;
    bool spurs{};
    uint32_t next_spu_id=0x04000000; // process-wide: stale IDs cannot alias newly created groups
    std::shared_ptr<SpursScheduler> scheduler;
    rsx::IoMap gcm;
    AudioContext audio;
    bool loaded=false;
    bool io=false;
    unsigned ports=0;
    struct Slot { uint32_t descriptor{},data{}; };
    struct Event {
        uint64_t status,param;
        unsigned next=0;
        // Nonzero only for one-shot callbacks addressed to a descriptor.
        uint32_t direct=0;
    };
    std::array<Slot,4> callbacks{};
    std::deque<Event> pending;
    struct CallbackDispatch {
        uint64_t sp,toc,lr;
        uint32_t owner;
        std::size_t event_count;
        bool entered{};
    };
    std::optional<CallbackDispatch> dispatch;
};
}
