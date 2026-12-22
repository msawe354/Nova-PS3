#include "media/PamfProgram.hpp"
#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>

using nova::media::PamfProgram;
namespace {
using Bytes=std::vector<uint8_t>;
void put(Bytes& b,size_t at,uint32_t v) {
    for(unsigned i=0;i<4;++i) b[at+i]=uint8_t(v>>(24-i*8));
}
Bytes fixture() {
    Bytes b(3*2048);
    put(b,0,0x50414d46);put(b,4,0x30303431);put(b,8,2);put(b,12,1);
    put(b,0x50,0x64);put(b,0x70,0x44);put(b,0x82,0x32);
    put(b,0x6a,1);b[0x6f]=b[0x81]=b[0x87]=1;
    b[0x88]=2;b[0x8c]=0xe2;put(b,0x90,0xb8);put(b,0x94,3);
    for(size_t i=4096;i<b.size();++i) b[i]=uint8_t(i*131+19);
    return b;
}
auto source(const Bytes& b,size_t& pos) {
    return [&](std::span<uint8_t> dst) {
        const auto n=std::min({dst.size(),b.size()-pos,size_t(5)});
        std::copy_n(b.data()+pos,n,dst.data());pos+=n;return n;
    };
}
void check(bool ok,const char* msg) {if(!ok) throw std::runtime_error(msg);}
template<class F> void invalid(F f) {
    try {f();} catch(const std::runtime_error&) {return;}
    throw std::runtime_error("accepted invalid PAMF");
}
}
int main() try {
    auto b=fixture();
    size_t pos=0;
    PamfProgram p(source(b,pos),b.size());
    check(pos==4096 && p.size()==2048 && p.offset()==4096 && p.video_id()==0xe2 &&
          p.codec()==PamfProgram::Codec::Mpeg2,"wrong range or stream");
    std::array<uint8_t,31> out{};
    for(size_t i=4096;i<b.size();) {
        const auto n=p.read(out);
        check(n && std::equal(out.begin(),out.begin()+n,b.begin()+i),"payload mismatch");
        i+=n;
    }
    check(!p.read(out) && !p.read(out),"unstable EOF");
    auto bad=[&](size_t at,uint32_t value) {
        auto copy=b;put(copy,at,value);size_t cur=0;
        invalid([&]{PamfProgram reject(source(copy,cur),b.size());});
    };
    bad(0,0);bad(4,0x30303432);bad(8,0);bad(8,UINT32_MAX);
    bad(12,2);bad(0x10,1);bad(0x6a,2);bad(0x50,UINT32_MAX);
    bad(0x70,0);bad(0x82,1);bad(0x88,0x99000000);
    bad(0x8c,0xc0000000);bad(0x90,0x50);bad(0x94,UINT32_MAX);
    auto av=b;put(av,0x6a,2);av[0x87]=2;
    put(av,0x50,0x94);put(av,0x70,0x74);put(av,0x82,0x62);put(av,0x90,0xe8);
    av[0xb8]=0x80;av[0xbc]=0xbd;av[0xbd]=0x42;av[0xca]=2;av[0xcb]=1;av[0xcc]=0x40;
    auto stereo=[&](const Bytes& bytes) {
        size_t cur=0;PamfProgram track(source(bytes,cur),bytes.size());
        check(track.video_id()==0xe2 && track.lpcm_id()==0x42,"wrong AV stream IDs");
    };
    stereo(av);
    auto swapped=av;std::swap_ranges(swapped.begin()+0x88,swapped.begin()+0xb8,swapped.begin()+0xb8);
    stereo(swapped);
    for(auto [at,value]:std::array<std::pair<size_t,uint8_t>,7>{{{0xbc,0xe0},{0xbd,0x20},
            {0xca,6},{0xcb,2},{0xcc,0x80},{0xb8,2},{0x88,0x80}}}) {
        auto copy=av;copy[at]=value;invalid([&]{stereo(copy);});
    }
    pos=0;b.resize(2047);
    invalid([&]{PamfProgram reject(source(b,pos),6144);});
    b=fixture();pos=0;b.resize(4097);
    PamfProgram short_file(source(b,pos),6144);
    check(short_file.read(out)==1,"short data source not read");
    invalid([&]{short_file.read(out);});
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
