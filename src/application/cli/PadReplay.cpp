#include "application/cli/PadReplay.hpp"
#include <charconv>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nova {
namespace {
unsigned hex_byte(std::string_view field) {
    unsigned result{};
    const auto end=field.data()+field.size();
    const auto [parsed,error]=std::from_chars(field.data(),end,result,16);
    if(error!=std::errc{} || parsed!=end) throw std::runtime_error("Invalid pad replay byte.");
    return result;
}
}
PadSampler load_pad_replay(const std::filesystem::path& path) {
    if(!std::filesystem::is_regular_file(path))
        throw std::runtime_error("Pad replay must be a regular file.");
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    auto size=in.tellg();
    if(size<=0 || size>8192) throw std::runtime_error("Missing, empty or oversized pad replay.");
    std::string input(std::size_t(size),'\0');
    if(!in.seekg(0).read(input.data(),size)) throw std::runtime_error("Short pad replay read.");

    std::vector<PadSample> samples;
    std::string_view text(input);
    const auto line=[&] {
        const auto next=text.find('\n');
        auto row=text.substr(0,next);
        text=next==text.npos?std::string_view{}:text.substr(next+1);
        if(row.ends_with('\r')) row.remove_suffix(1);
        return row;
    };
    if(line()!="NOVA-PAD-1") throw std::runtime_error("Invalid pad replay header.");
    while(!text.empty()) {
        auto row=line();
        if(row.size()!=5 || row[2]!=' ' || samples.size()==1024)
            throw std::runtime_error("Invalid pad replay row or sample limit.");
        PadSample sample;
        sample.d1=uint8_t(hex_byte(row.substr(0,2)));
        sample.d2=uint8_t(hex_byte(row.substr(3,2)));
        samples.push_back(sample);
    }
    if(samples.empty()) throw std::runtime_error("Pad replay has no samples.");
    return [states=std::move(samples),next=std::size_t{}](unsigned port,PadSample& out) mutable {
        if(port!=0) return false;
        out=next<states.size()?states[next++]:PadSample{};
        return true;
    };
}
}
