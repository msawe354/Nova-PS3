#include "media/Mpeg2Decoder.hpp"
#include <iostream>
#include <stdexcept>

using namespace nova::media;
template<class E, class F>
void expect(F f) {
    try { f(); }
    catch(const E&) { return; }
    throw std::runtime_error("decoder accepted an invalid operation");
}
int main() {
    try {
        expect<std::invalid_argument>([]{ Mpeg2Decoder no_sink({}); });
        auto unused = [](Yuv420Picture){ throw std::runtime_error("unexpected picture"); };
        Mpeg2Decoder empty(unused);
        empty.finish();
        expect<std::logic_error>([&]{ empty.finish(); });
        expect<std::logic_error>([&]{ empty.push({{}, {}, {0}}); });
        Mpeg2Decoder zero(unused);
        expect<std::invalid_argument>([&]{ zero.push({}); });
        Mpeg2Decoder timestamp(unused);
        expect<std::invalid_argument>([&]{ timestamp.push({uint64_t{1} << 33, {}, {0}}); });
        Mpeg2Decoder oversize(unused);
        Mpeg2AccessUnit large;
        large.bytes.resize(16u * 1024 * 1024 + 1);
        expect<std::invalid_argument>([&]{ oversize.push(large); });
    } catch(const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
