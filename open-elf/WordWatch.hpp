#pragma once
#include "cpu/ppu/PPU.hpp"
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string_view>

// This header is compiled ONLY by nova-open. Observe one guest-effective RAM
// word; never dump the word, neighboring bytes, instruction or registers.
namespace nova {
class OpenWordWatch {
    const Ppu& p;
    uint32_t ea;
    std::optional<uint32_t> last;
    uint64_t reads{},stores{},changes{},events{},reads_before_store{};
    struct Mark { const char* kind{};uint64_t pc{};uint32_t thread{}; };
    Mark first_change{},first_store{};
    static void print_mark(const char* name,const Mark& m) {
        if(m.kind)std::fprintf(stderr," %s=%s:%u:0x%llx",name,m.kind,m.thread,static_cast<unsigned long long>(m.pc));
        else std::fprintf(stderr," %s=none",name);
    }
    static constexpr uint64_t cap=64;
    std::optional<uint32_t> sample() const {
        try {
            const auto i=p.backing(ea,4,MemoryManager::Read);
            uint32_t value;std::memcpy(&value,p.memory.data()+i,4);return value;
        } catch(const std::out_of_range&) {return {};}
    }
    void event(const char* kind,uint64_t pc,uint32_t thread) {
        if(events++>=cap) return;
        std::fprintf(stderr,"NOVA_OPEN_WORD event=%s address=0x%x thread=%u pc=0x%llx state=%s ppu_stores=%llu\n",
            kind,ea,thread,static_cast<unsigned long long>(pc),
            !last?"unmapped":*last?"nonzero":"zero",static_cast<unsigned long long>(stores));
    }
public:
    OpenWordWatch(const Ppu& cpu,uint32_t addr):p(cpu),ea(addr),last(sample()) {
        if(!last) throw std::runtime_error("open word watch requires readable static guest RAM");
        event("initial",p.pc,p.id);
    }
    OpenWordWatch(const OpenWordWatch&)=delete;
    ~OpenWordWatch() {
        std::fprintf(stderr,"NOVA_OPEN_WORD summary reads=%llu stores=%llu changes=%llu omitted=%llu before_first_ppu_store=%llu",
            static_cast<unsigned long long>(reads),static_cast<unsigned long long>(stores),
            static_cast<unsigned long long>(changes),static_cast<unsigned long long>(events>cap?events-cap:0),
            static_cast<unsigned long long>(reads_before_store));
        print_mark("first_change",first_change);print_mark("first_store",first_store);std::fputc('\n',stderr);
    }
    static void setup(std::optional<OpenWordWatch>& watch,const Ppu& cpu) {
        const char* arg=std::getenv("NOVA_OPEN_WATCH_WORD");if(!arg)return;
        std::string_view s(arg);if(s.starts_with("0x") || s.starts_with("0X"))s.remove_prefix(2);
        uint32_t value{};auto [end,err]=std::from_chars(s.data(),s.data()+s.size(),value,16);
        if(err!=std::errc{} || end!=s.data()+s.size() || (value&3) || value>=0x30000000u)
            throw std::runtime_error("open word watch expects an aligned hexadecimal static RAM address");
        watch.emplace(cpu,value);
    }
    // Do not infer repeated stores or reads from a value change. The full
    // D-form word accesses below are the only access counters we report.
    enum class Access { other,load,store };
    Access classify(uint32_t op) const {
        const unsigned primary=op>>26,ra=(op>>16)&31;
        if(primary!=32 && primary!=33 && primary!=36 && primary!=37)return Access::other;
        if((ra?p.gpr[ra]:0)+static_cast<int16_t>(op)!=ea)return Access::other;
        return primary<36?Access::load:Access::store;
    }
    void observe(const char* change_kind,uint64_t pc,uint32_t thread,Access op=Access::other) {
        const auto now=sample();const bool changed=now!=last;last=now;
        if(changed) {
            if(!changes)first_change={op==Access::store?"ppu-store":change_kind,pc,thread};
            ++changes;
        }
        if(op==Access::load){if(!stores)++reads_before_store;++reads;event("ppu-read",pc,thread);}
        else if(op==Access::store){if(!stores)first_store={"ppu-store",pc,thread};++stores;event("ppu-store",pc,thread);}
        else if(changed)event(change_kind,pc,thread);
    }
};
}
