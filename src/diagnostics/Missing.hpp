#pragma once
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>

namespace nova {
inline bool explore_missing() {
    static const bool enabled=[]{
        auto value=std::getenv("NOVA_STUB_MISSING");
        return value && std::string_view(value)=="1";
    }();
    return enabled;
}
struct MissingSummary {
    std::map<std::string,unsigned long long> calls;
    template<class... Args> void record(std::string key,const char* format,Args... args) {
        if(++calls[key]==1) {
            std::fprintf(stderr,"NOVA stub %s ",key.c_str());
            std::fprintf(stderr,format,args...);
            std::fputc('\n',stderr);
        }
    }
    template<class Registers> void guest(std::string key,const Registers& r) {
        record(key,"r3=%llx r4=%llx r5=%llx r6=%llx",
            (unsigned long long)r[3],(unsigned long long)r[4],(unsigned long long)r[5],(unsigned long long)r[6]);
    }
    ~MissingSummary() {
        std::fprintf(stderr,"NOVA stub summary (%zu distinct)\n",calls.size());
        for(auto& [key,count]:calls) std::fprintf(stderr,"  %s x%llu\n",key.c_str(),count);
    }
};
inline MissingSummary& missing_calls() {
    static MissingSummary summary;
    return summary;
}
}
