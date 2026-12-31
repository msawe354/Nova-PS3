#pragma once
#include <cstdint>
#include <map>
#include <vector>
namespace nova {
struct Ppu;
struct ThreadState;
// Kernel handle mutexes, separate from guest-memory-resident lightweight mutexes.
class PrivateMutexes {
    struct Mutex {
        uint32_t protocol,owner{},recursions{};
        bool recursive{};
        std::vector<uint32_t> queue; // guest thread IDs, in arrival order
    };
    struct Wait {uint32_t object;uint64_t deadline;uint32_t result{};bool ready{};};
    std::map<uint32_t,Mutex> objects;
    std::map<uint32_t,Wait> waits;
    uint32_t serial=0x19000000;
    void expire(Mutex&,uint64_t);
public:
    uint32_t syscall(Ppu&,uint32_t op);
    bool blocked(ThreadState&,uint64_t now,uint64_t& next_wake);
};
}
