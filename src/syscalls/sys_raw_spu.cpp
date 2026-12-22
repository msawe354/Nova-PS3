#include "kernel/LV2Kernel.hpp"
namespace nova {
uint32_t Lv2::spu_call(Ppu& p) {
    constexpr uint32_t invalid=0x80010002, busy=0x8001000a, fault=0x8001000d;
    auto a=p.gpr[3],b=p.gpr[4];
    switch(p.gpr[11]) {
    case 169:
        if(!a || a>6 || b>a || b>raw.size()) return invalid;
        if(spu_count) return busy;
        spu_count=a;
        raw_limit=b;
        return 0;
    case 160:
        if(b) return invalid;
        if(!a || !p.pages.allows(a,4,MemoryManager::Write)) return fault;
        for(unsigned i=0;i<raw_limit;++i) {
            if(raw[i]) continue;
            raw[i]=std::make_shared<RawSpu>();
            p.raw_spu[i]=raw[i];
            p.store(a,i);
            return 0;
        }
        return 0x80010001;
    case 161:
        if(a>=raw_limit || !raw[a]) return 0x80010005;
        raw[a].reset();
        p.raw_spu[a].reset();
        return 0;
    case 196: case 197:
        if(a>=raw_limit || !raw[a]) return 0x80010005;
        if(p.gpr[11]==196) {
            if(b>3) return invalid;
            raw[a]->signals.config=uint32_t(b);
        } else {
            if(!b || !p.pages.allows(b,4,MemoryManager::Write)) return fault;
            p.store(b,raw[a]->signals.config);
        }
        return 0;
    case 163: {
        if(a>=raw_limit || !raw[a]) return 0x80010005;
        if(!b || !p.pages.allows(b,4,MemoryManager::Write)) return fault;
        const auto word=raw[a]->take_outbound(true);
        if(!word) return busy;
        p.store(b,*word);
        return 0;
    }
    default: return invalid;
    }
}
}
