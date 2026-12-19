#pragma once
#include "spu/SPU.hpp"
#include <map>

namespace nova {
struct SpursScheduler {
    struct Worker {
        uint32_t id;
        Spu spu;
        bool running{};
    };
    struct Group {
        uint32_t id{},priority{},ppu_priority{};
        bool exit_when_idle{};
        std::string name;
        std::vector<Worker> workers;
        bool busy() const {
            return std::ranges::any_of(workers,[](auto& w){return w.running;});
        }
    };
    std::map<uint32_t,Group> groups;
    uint32_t next_id=0x04000000;
    bool active{};
    Worker* find(uint64_t id) {
        for(auto& [addr,group]:groups)
            for(auto& w:group.workers) if(w.id==id) return &w;
        return nullptr;
    }
    void start(Worker& w,uint32_t pc) {
        if(w.running || pc>=w.spu.ls.size() || pc%4) throw std::runtime_error("invalid SPU dispatch");
        w.spu.pc=pc;
        w.spu.stopped=false;
        w.spu.waiting=false;
        w.running=active=true;
    }
    void tick() {
        if(!active) return;
        active=false;
        for(auto& [addr,group]:groups) {
            for(auto& w:group.workers) {
                if(!w.running) continue;
                w.spu.step();
                w.running=!w.spu.stopped;
                active|=w.running;
            }
        }
    }
};
}
