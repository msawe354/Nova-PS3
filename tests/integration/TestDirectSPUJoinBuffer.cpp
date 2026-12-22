#include "scheduler/guest/SpursScheduler.hpp"
#include <iostream>
int main(){
    nova::Ppu p(65536);
    nova::SpursScheduler s;
    auto& g=s.direct[7];
    g.state=nova::SpursScheduler::DirectGroup::State::running;
    g.cause=1;g.status=42;g.cause_out=0x3000;g.status_out=0x10000;
    g.joiner=5;p.threads.other[5].id=5;p.store(0x3000,0xdeadbeef);
    if(s.direct_ready(p,5) || !s.direct_ready(p,9))return 1;
    g.state=nova::SpursScheduler::DirectGroup::State::ended;
    if(!s.direct_ready(p,5) || p.threads.other.at(5).gpr[3]!=0x8001000d ||
       p.load(0x3000)!=0xdeadbeef || g.joiner || g.state!=nova::SpursScheduler::DirectGroup::State::ended)return 2;
    g.joiner=5;g.cause_out=0x3000;g.status_out=0x3004;
    if(!s.direct_ready(p,5) || p.load(0x3000)!=1 || p.load(0x3004)!=42 ||
       g.state!=nova::SpursScheduler::DirectGroup::State::joined)return 3;
    std::cout<<"waiting PPU retained both results on fault and retried after revalidation\n";
}
