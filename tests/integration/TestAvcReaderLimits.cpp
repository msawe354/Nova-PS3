#include "media/AvcAnnexBUnits.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string_view>
using namespace nova::media;
namespace {
template<class F> void reject(F f,std::string_view expected) {
    try {f();} catch(const std::exception& e) {
        if(e.what()==expected) return;
        throw;
    }
    throw std::runtime_error("accepted an invalid AVC stream input");
}
}
int main() try {
    reject([]{AvcAnnexBUnits missing({});},"missing AVC elementary stream source");
    AvcAnnexBUnits empty([](auto){return 0;});
    if(empty.next() || empty.next()) return 1;
    AvcAnnexBUnits bad_count([](auto bytes){return bytes.size()+1;});
    reject([&]{bad_count.next();},"invalid AVC source byte count");
    // Simulated unterminated input. No frame, timestamp, or unbounded accumulation.
    size_t received=0;
    AvcAnnexBUnits large([&](auto out){
        std::ranges::fill(out,0x55);
        received+=out.size();
        if(received>18*1024*1024) throw std::runtime_error("AVC parser did not enforce limit");
        return out.size();
    });
    reject([&]{large.next();},"AVC access unit exceeds the byte limit");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 2;}
