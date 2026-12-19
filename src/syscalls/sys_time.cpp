#include "cpu/ppu/PPU.hpp"
#include <chrono>
#include <ctime>
#ifdef _WIN32
#include <windows.h>
#endif
namespace nova {
uint32_t local_timezone(Ppu& p) {
    auto zone=p.gpr[3],dst=p.gpr[4];
    if(!zone || !dst) return 0x8001000d;
    try {
        p.translate(zone,4,MemoryManager::Write);
        p.translate(dst,4,MemoryManager::Write);
    } catch(const std::out_of_range&) {return 0x8001000d;}
#ifdef _WIN32
    TIME_ZONE_INFORMATION info{};
    auto status=GetTimeZoneInformation(&info);
    if(status==TIME_ZONE_ID_INVALID) return 0x8001002b;
    p.store(zone,-info.Bias-info.StandardBias);
    p.store(dst,status==TIME_ZONE_ID_DAYLIGHT?info.StandardBias-info.DaylightBias:0);
#else
    auto now=std::time(nullptr);
    std::tm local{};
    if(!localtime_r(&now,&local)) return 0x8001002b;
    auto standard=local;
    standard.tm_isdst=0;
    auto delta=std::difftime(std::mktime(&standard),now)/60;
    p.store(zone,int(local.tm_gmtoff/60)-int(delta));
    p.store(dst,int(delta));
#endif
    return 0;
}
uint32_t current_time(Ppu& p) {
    using namespace std::chrono;
    auto sec=p.gpr[3],ns=p.gpr[4];
    if(!sec || !ns) return 0x8001000d;
    try {
        p.translate(sec,8,MemoryManager::Write);
        p.translate(ns,8,MemoryManager::Write);
    } catch(const std::out_of_range&) {return 0x8001000d;}
    auto now=system_clock::now().time_since_epoch();
    auto seconds_part=floor<seconds>(now);
    auto timestamp=uint64_t(seconds_part.count());
    p.store(sec,timestamp>>32);
    p.store(sec+4,uint32_t(timestamp));
    p.store(ns,0);
    p.store(ns+4,duration_cast<nanoseconds>(now-seconds_part).count());
    return 0;
}
}
