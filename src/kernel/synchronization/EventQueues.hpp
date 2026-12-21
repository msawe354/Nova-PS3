#pragma once
#include <cstdint>
#include <map>
#include <optional>

namespace nova {
struct Ppu;
struct ThreadState;

// This first LV2 queue producer is cellAudio; general event ports and IPC
// queues are outside this subset. A pending audio wake-up is coalesced.
class EventQueues {
    struct Queue {
        uint64_t key{};
        std::optional<uint64_t> ready_at;
        bool subscribed{};
    };
    std::map<uint32_t,Queue> entries;
    uint32_t serial=0x48000000,subscribers{};
public:
    uint32_t create_audio(Ppu&,uint64_t queue_out,uint64_t key_out);
    uint32_t subscribe_audio(Ppu&,uint64_t key,bool attach);
    void detach_audio();
    void notify_audio(uint64_t ready_at);
    bool has_audio_subscribers() const {return subscribers!=0;}
    bool drives_audio(uint32_t id) const;
    uint32_t syscall(Ppu&,uint32_t op);
    bool waiting(ThreadState&,uint64_t now);
};
}
