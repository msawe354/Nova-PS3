#include "media/PamfLpcm.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using Bytes=std::vector<uint8_t>;
Bytes begin() { return {0,0,1,0xba,0x44,0,4,0,4,1,0,0,3,0xf8}; }
void packet(Bytes& ps, const Bytes& payload, uint8_t flags=0x80,uint8_t stream_id=0xbd) {
    const unsigned len=payload.size()+3;
    ps.insert(ps.end(),{0,0,1,stream_id,uint8_t(len>>8),uint8_t(len),flags,0,0});
    ps.insert(ps.end(),payload.begin(),payload.end());
}
Bytes parse(const Bytes& b) {
    size_t pos=0;
    nova::media::MpegProgramStream ps([&](std::span<uint8_t> out) {
        const size_t n=std::min({b.size()-pos,out.size(),size_t(2)});
        std::copy_n(b.begin()+pos,n,out.begin());pos+=n;return n;
    });
    nova::media::PamfLpcm pcm(ps,0x42);
    Bytes samples;
    while(auto next=pcm.next()) {
        if(next->empty() || next->size()%4) throw std::runtime_error("bad block size");
        samples.insert(samples.end(),next->begin(),next->end());
    }
    if(pcm.next()) throw std::runtime_error("unstable EOF");
    return samples;
}
template<class F> void reject(F run) {
    try {run();} catch(const std::runtime_error&) {return;}
    throw std::runtime_error("accepted invalid LPCM");
}
}
int main() try {
    const Bytes input{0x12,0x34,0xfe,0xdc,0,0,0x80,0,0x7f,0xff,0xbe,0xef};
    const Bytes expected{0x34,0x12,0xdc,0xfe,0,0,0,0x80,0xff,0x7f,0xef,0xbe};
    // Cut at every possible byte, and once with a full PES per byte.
    for(size_t step=1;step<=input.size();++step) {
        auto ps=begin();
        for(size_t i=0;i<input.size();) {
            auto n=std::min(step,input.size()-i);
            Bytes payload{0x42,0x31,0x40,0};
            payload.insert(payload.end(),input.begin()+i,input.begin()+i+n);i+=n;
            packet(ps,payload);packet(ps,{0x43,0xff,0,0,0x5a}); // different sub-ID
            packet(ps,{0x00,0x00,0x01,0xbd},0x80,0xe0); // video payload isn't a PES
        }
        if(parse(ps)!=expected) throw std::runtime_error("PCM channels or byte order differ");
    }
    for(const Bytes& payload:std::vector<Bytes>{{},{0x42},{0x42,0x31,0x40},
            {0x42,0x32,0x40,0},{0x42,0x31,0x80,0},{0x42,0x31,0x40,0,1,2,3}}) {
        auto ps=begin();packet(ps,payload);reject([&]{parse(ps);});
    }
    auto scrambled=begin();packet(scrambled,{0x42,0x31,0x40,0,1,2,3,4},0xb0);
    reject([&]{parse(scrambled);});
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
