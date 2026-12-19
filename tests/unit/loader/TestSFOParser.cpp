#include "loader/sfo/SFOMetadata.hpp"
#include "../../fixtures/SFO.hpp"
#include <stdexcept>
int main() {
    auto s=sample_sfo();
    auto info=nova::parse_sfo(s);
    if(info.title!="Nova" || info.id!="TEST00001") return 1;
    for(size_t n=0;n<s.size();++n) {
        try { nova::parse_sfo(std::span(s).first(n)); return 2; }
        catch(const std::runtime_error&) {}
    }
    for(unsigned pos:{8,12,16,20,24,32,72}) {
        auto bad=s;
        bad[pos]=255;
        try { nova::parse_sfo(bad); return 3; }
        catch(const std::runtime_error&) {}
    }
}
