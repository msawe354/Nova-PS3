#include "gpu/vulkan/ScanoutConversion.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <vector>

namespace {
using Converter=void(*)(std::span<const uint8_t>,unsigned,unsigned,uint8_t*,unsigned,unsigned);
// The previous presentation loop. Pass both extents at runtime, as in the window backend.
void reference(std::span<const uint8_t> src,unsigned w,unsigned h,uint8_t* dst,unsigned ow,unsigned oh) {
    for(unsigned y=0;y<oh;++y) {
        auto row=src.data()+4*w*(y*h/oh);
        for(unsigned x=0;x<ow;++x) {
            auto pixel=row+4*(x*w/ow);
            *dst++=pixel[3];*dst++=pixel[2];*dst++=pixel[1];*dst++=255;
        }
    }
}
bool compare(unsigned w,unsigned h) {
    std::vector<uint8_t> input(4*w*h),old(input.size()),current(input.size());
    for(size_t i=0;i<input.size();++i) input[i]=uint8_t((i>>7)+i*31);
    auto measure=[&](Converter convert,std::vector<uint8_t>& output) {
        using namespace std::chrono;
        Converter volatile fn=convert;
        auto start=steady_clock::now();
        for(int n=0;n<4;++n) fn(input,w,h,output.data(),w,h);
        return duration<double,std::micro>(steady_clock::now()-start).count()/4;
    };
    measure(reference,old);
    measure(nova::rsx::convert_scanout,current);
    if(old!=current) return false;
    std::array<double,15> before{},after{};
    for(size_t i=0;i<before.size();++i) {
        input[i*4+1]^=255;
        if(i%2) before[i]=measure(reference,old);
        after[i]=measure(nova::rsx::convert_scanout,current);
        if(!(i%2)) before[i]=measure(reference,old);
        if(old!=current) return false;
    }
    std::ranges::sort(before);
    std::ranges::sort(after);
    std::printf("%ux%u CPU conversion only, median us per frame, reference %.2f, native %.2f\n",
                w,h,before[before.size()/2],after[after.size()/2]);
    return true;
}
}
int main() {
    return compare(1280,720) && compare(1920,1080)?0:1;
}
