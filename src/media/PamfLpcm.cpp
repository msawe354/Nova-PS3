#include "media/PamfLpcm.hpp"
#include <stdexcept>
#include <algorithm>

namespace nova::media {
PamfLpcm::PamfLpcm(MpegProgramStream& stream,uint8_t id):stream_(stream),id_(id) {
    if((id_&0xf0)!=0x40) throw std::invalid_argument("unsupported PAMF LPCM substream");
}
std::optional<std::vector<uint8_t>> PamfLpcm::next() {
    while(auto pes=stream_.next_private1()) {
        const auto& b=pes->bytes;
        if(b.empty()) throw std::runtime_error("empty private PES");
        if(b[0]!=id_) continue;
        if(b.size()<4 || b[1]!=0x31 || (b[2]&0xc0)!=0x40)
            throw std::runtime_error("unsupported PAMF stereo LPCM packet");
        // The lower bits in the subheader describe AU boundaries; do not drop
        // audio at these boundaries or treat them as byte padding.
        std::vector<uint8_t> result;
        result.reserve(count_+b.size()-4);
        result.insert(result.end(),tail_.begin(),tail_.begin()+count_);
        result.insert(result.end(),b.begin()+4,b.end());
        count_=result.size()%4;
        std::copy_n(result.end()-count_,count_,tail_.begin());
        result.resize(result.size()-count_);
        for(size_t i=0;i<result.size();i+=2) std::swap(result[i],result[i+1]);
        if(!result.empty()) return result;
    }
    if(count_) throw std::runtime_error("truncated stereo LPCM sample frame");
    return {};
}
}
