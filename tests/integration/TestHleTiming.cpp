#include "diagnostics/HleTiming.hpp"
#include "lle/HybridModuleManager.hpp"
#include <stdexcept>
using namespace nova;
namespace {uint64_t ticks{};uint64_t test_clock() noexcept {return ticks;}}
int main() {
    HleTiming timed(test_clock);
    ticks=100;
    timed.measure([&]{
        ticks=120;
        try {
            timed.measure([&]{ticks=150; throw 7;});
            throw std::logic_error("expected inner failure");
        } catch(int n) {if(n!=7) throw;}
        ticks=190;
    });
    const auto t=timed.totals();
    if(t.calls!=2||t.exceptions!=1||t.inclusive_ns!=120||t.exclusive_ns!=90||t.max_call_ns!=90||t.max_depth!=2) return 1;
    ticks=200;
    try {
        timed.measure([&]{ticks=220; timed.measure([&]{ticks=240;throw 11;});});
        return 9;
    } catch(int n) {if(n!=11) return 10;}
    const auto after=timed.totals();
    if(after.calls!=4||after.exceptions!=3||after.inclusive_ns!=180||after.exclusive_ns!=130||after.max_depth!=2) return 11;
    // Two independent sessions, an absent PC, unresolved import and LLE are not timed.
    HleTiming other(test_clock);
    Ppu p(4096);
    HybridModuleManager m;
    m.bind(128,"sys_libc",0x2f45d39c); // strlen
    m.bind(132,"absent",0x123);
    m.bind(136,"guest",0x123);
    m.add_export("guest",0x123,256,0);
    p.pc=88;if(m.invoke(p,&other)) return 2;
    p.pc=132;try {m.invoke(p,&other);return 3;} catch(const std::runtime_error&) {}
    p.pc=136;if(!m.invoke(p,&other)||p.pc!=256||other.totals().calls) return 4;
    auto run=[&](HleTiming* timer) {
        p.pc=128;p.lr=384;p.gpr[3]=512;p.store(512,0x61620000); // "ab"
        return m.invoke(p,timer)&&p.gpr[3]==2&&p.pc==384;
    };
    if(!run(nullptr)||other.totals().calls||!run(&other)) return 5;
    p.pc=128;p.gpr[3]=4096;
    try {m.invoke(p,&other);return 6;} catch(const std::runtime_error&) {}
    if(other.totals().calls!=2||other.totals().exceptions!=1||other.totals().max_depth!=1) return 7;
    return timed.totals().calls==4 ? 0 : 8;
}
