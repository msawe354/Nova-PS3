#pragma once
#include <chrono>
#include <cstdint>
namespace nova {
inline uint64_t timebase() {
    using namespace std::chrono;
    using Tick=duration<uint64_t,std::ratio<1,79800000>>;
    return duration_cast<Tick>(steady_clock::now().time_since_epoch()).count();
}
}
