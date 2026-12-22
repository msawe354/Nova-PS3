#include "cpu/ppu/PPU.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <iostream>
#include <thread>

namespace {
bool wait_in_fresh_thread() {
    bool ok=false;
    std::thread worker([&] {
        try {
            nova::Ppu p(65536);
            for(unsigned i=0;i<2;++i) {
                const auto deadline=nova::thread_clock()+4000;
                p.deadline=deadline;
                if(!p.threads.schedule(p) || p.deadline || nova::thread_clock()<deadline) return;
            }
            ok=true;
        } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';}
    });
    worker.join();
    return ok;
}
}

int main() {
    // Prime the C++ thread runtime, then repeatedly create and retire separate
    // scheduling threads. A leaked private timer would leave one handle per thread.
    for(unsigned i=0;i<4;++i) if(!wait_in_fresh_thread()) return 1;
    DWORD before{},after{};
    if(!GetProcessHandleCount(GetCurrentProcess(),&before)) return 2;
    for(unsigned i=0;i<48;++i) if(!wait_in_fresh_thread()) return 3;
    if(!GetProcessHandleCount(GetCurrentProcess(),&after)) return 4;
    std::cout<<"48 scheduling threads: handles before="<<before<<" after="<<after<<'\n';
    return after<=before+2?0:5; // allow a small runtime fluctuation, not per-thread growth
}
