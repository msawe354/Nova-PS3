#pragma once
#include <cstdint>
#include <cstring>
#include <stdexcept>

namespace nova::rsx {
// Generated indices address already-decoded vertices (at most 65536).
// Keep the original guest primitive boundary across FIFO batch packets.
struct QuadElements {
    bool enabled,strip;
    unsigned groups;
    QuadElements(unsigned mode,unsigned vertices):enabled(mode==8 || mode==9),strip(mode==9),groups(0) {
        if(vertices>65536) throw std::runtime_error("invalid GCM vertex count");
        if(enabled && vertices>=4) groups=strip?(vertices/2-1):vertices/4;
    }
    unsigned count() const { return 6*groups; }
    void write(uint8_t* dest) const {
        for(unsigned n=0;n<groups;++n) {
            const unsigned base=n*(strip?2:4);
            const auto a=uint16_t(base),b=uint16_t(base+1);
            const auto c=uint16_t(base+(strip?3:2)),d=uint16_t(base+(strip?2:3));
            const uint16_t indices[]={a,b,c,a,c,d};
            std::memcpy(dest+12*n,indices,sizeof indices); // host-native Vulkan indices
        }
    }
};
}
