#pragma once
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>

namespace nova::rsx {
struct VertexRange {unsigned first,count;};
// Generated indices address already-decoded vertices (at most 65536).
// FIFO packets do not break a primitive; a guest restart index does.
struct QuadElements {
    bool enabled,strip;
    unsigned groups{};
    std::span<const VertexRange> segments;
    unsigned groups_for(unsigned n) const {return !enabled || n<4?0:strip?n/2-1:n/4;}
    QuadElements(unsigned mode,unsigned vertices,std::span<const VertexRange> ranges={}):
        enabled(mode==8 || mode==9),strip(mode==9),segments(ranges) {
        if(vertices>65536) throw std::runtime_error("invalid GCM vertex count");
        if(segments.empty()) groups=groups_for(vertices);
        else {
            unsigned end=0;
            for(const auto& run:segments) {
                if(run.first<end || run.first>vertices || run.count>vertices-run.first)
                    throw std::runtime_error("invalid GCM primitive restart range");
                end=run.first+run.count;groups+=groups_for(run.count);
            }
        }
    }
    unsigned count() const {return 6*groups;}
    void write(uint8_t* dest) const {
        auto emit=[&](unsigned first,unsigned n) {
            for(unsigned i=0;i<n;++i) {
                const unsigned base=first+i*(strip?2:4);
                const auto a=uint16_t(base),b=uint16_t(base+1);
                const auto c=uint16_t(base+(strip?3:2)),d=uint16_t(base+(strip?2:3));
                const uint16_t indices[]={a,b,c,a,c,d};
                std::memcpy(dest,indices,sizeof indices);dest+=sizeof indices;
            }
        };
        if(segments.empty()) emit(0,groups);
        else for(const auto& run:segments) emit(run.first,groups_for(run.count));
    }
};
}
