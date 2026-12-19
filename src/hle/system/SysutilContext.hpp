#pragma once
#include "rsx/RSXMemory.hpp"
#include "loader/sfo/SFOMetadata.hpp"
#include <array>
#include <cstdint>
#include <deque>
#include <memory>
namespace nova {
class Bdvd;
struct DiscFileTable;
struct SpursScheduler;
struct AudioContext {
    struct Port {
        uint32_t base{},channels{},blocks{},bytes{};
        float level{1.f};
    };
    bool loaded{},initialized{};
    std::array<Port,8> ports{};
};
struct SysutilContext {
    bool modules_initialized{};
    bool avconf{};
    float gamma=1.f;
    std::array<std::shared_ptr<void>,2> video;
    bool game{},content_pending{};
    SFOMetadata metadata;
    struct TrophyService {
        bool loaded{},initialized{};
        std::array<uint32_t,16> handles{};
        uint32_t serial{};
    } trophy;
    struct NetworkPlatform {
        bool loaded{};
        uint64_t pool{},bytes{};
    } np;
    bool fs{};
    std::shared_ptr<const Bdvd> disc;
    std::shared_ptr<DiscFileTable> files;
    bool spurs{};
    std::shared_ptr<SpursScheduler> scheduler;
    rsx::IoMap gcm;
    AudioContext audio;
    bool loaded=false;
    bool io=false;
    unsigned ports=0;
    struct Slot { uint32_t descriptor{},data{}; };
    struct Event { uint64_t status,param; unsigned next=0; };
    std::array<Slot,4> callbacks{};
    std::deque<Event> pending;
};
}
