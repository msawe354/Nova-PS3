#pragma once
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace avc_test {
// Split only our generated Annex B fixture's first packet. Preserve every NAL
// byte; the first actual picture must have no copy of the initial SPS/PPS.
struct SetupSplit {std::vector<uint8_t> setup,sps,pps,picture;};
inline SetupSplit split_setup(const std::vector<uint8_t>& in) {
    struct Nal {std::size_t start,payload;};
    std::vector<Nal> nals;
    for(std::size_t i=0;i+3<in.size();) {
        std::size_t prefix=0;
        if(in[i]==0 && in[i+1]==0) {
            if(in[i+2]==1)prefix=3;
            else if(in[i+2]==0 && in[i+3]==1)prefix=4;
        }
        if(!prefix){++i;continue;}
        if(i+prefix>=in.size())throw std::runtime_error("truncated fixture NAL");
        nals.push_back({i,i+prefix});i+=prefix+1;
    }
    if(nals.empty() || nals.front().start)throw std::runtime_error("invalid fixture NAL prefix");
    SetupSplit out;bool sps=false,pps=false,idr=false;
    for(std::size_t j=0;j<nals.size();++j) {
        unsigned type=in[nals[j].payload]&31;
        sps|=type==7;pps|=type==8;idr|=type==5;
        auto& dst=(type==7 || type==8)?out.setup:out.picture;
        auto end=j+1<nals.size()?nals[j+1].start:in.size();
        dst.insert(dst.end(),in.begin()+nals[j].start,in.begin()+end);
        if(type==7 || type==8){
            auto& single=type==7?out.sps:out.pps;
            single.insert(single.end(),in.begin()+nals[j].start,in.begin()+end);
        }
    }
    if(!sps || !pps || !idr)throw std::runtime_error("fixture lacks SPS/PPS/IDR");
    return out;
}
}
