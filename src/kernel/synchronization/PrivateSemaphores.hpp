#pragma once
#include <cstdint>
#include <map>
#include <vector>
namespace nova {
struct Ppu;
struct ThreadState;
// All accesses run on the cooperative guest scheduler. No host semaphore or polling.
class PrivateSemaphores {
    struct Object {
        uint32_t available,max,protocol;
        std::vector<uint32_t> queue; // insertion order, independent of PPU ID
    };
    struct Wait {uint32_t object; uint64_t until; uint32_t result{}; bool ready{};};
    std::map<uint32_t,Object> objects;
    std::map<uint32_t,Wait> waits;
    uint32_t serial=0x1d000000;
    void expire(Object&,uint64_t);
public:
    uint32_t syscall(Ppu&,uint32_t);
    bool blocked(ThreadState&,uint64_t now,uint64_t& next_wake);
};
}
