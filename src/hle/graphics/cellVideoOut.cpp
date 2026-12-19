#include "hle/HLEModule.hpp"
namespace nova {
HostCall video_function(uint32_t nid) {
    if(nid==0x655a0364) return [](Ppu& p) {
        if(p.gpr[3] || !p.gpr[4]) {p.gpr[3]=0x8002b222;return;}
        p.store(p.gpr[4],std::bit_cast<uint32_t>(p.sysutil.gamma));
        p.gpr[3]=0;
    };
    if(nid==0x83a3ce59) return [](Ppu& p) {
        auto gamma=float(p.fpr[1]);
        if(p.gpr[3] || !(gamma>=0.8f && gamma<=1.2f)) {p.gpr[3]=0x8002b222;return;}
        p.sysutil.gamma=gamma;
        p.gpr[3]=0;
    };
    return nullptr;
}
}
