#include "scheduler/guest/SpursScheduler.hpp"
#include <iostream>

int main() {
    using S=nova::SpursScheduler;
    nova::Ppu p(65536);
    S s;
    auto& donor=s.direct[1];auto& receiver=s.direct[2];
    auto setup=[&](auto& g,unsigned slots){
        g.state=S::DirectGroup::State::running;
        g.threads.resize(slots);
        for(auto& t:g.threads){t.emplace();t->worker.id=slots;t->worker.running=true;}
    };
    setup(donor,2);setup(receiver,1);
    auto write=[](nova::Spu& spu,unsigned pc,uint32_t op){
        for(unsigned i=0;i<4;i++)spu.ls.at(pc+i)=uint8_t(op>>(24-8*i));
    };
    auto& a=donor.threads[0]->worker.spu;
    auto& b=donor.threads[1]->worker.spu;
    auto& c=receiver.threads[0]->worker.spu;
    for(auto* spu:{&a,&b,&c}){
        spu->reg[7][0]=17;
        write(*spu,0,0x100); // yield without a status word
        write(*spu,4,(0x10du<<21)|(28u<<7)|7); // mailbox = preserved register
        write(*spu,8,0x102); // individual exit
    }
    s.active=true;
    s.tick(&p,32);
    // The receiver got a turn; donor's other slot cannot consume the same
    // group's donated quantum. Neither reported a spurious exit.
    if(a.pc!=4 || b.pc!=0 || c.pc!=4 || !s.active ||
       a.stopped || c.stopped || a.outbox || donor.threads[0]->exit_status)return 1;
    s.tick(&p,32);
    if(b.pc!=4 || a.pc!=4 || receiver.threads[0]->exit_status!=17 ||
       receiver.state!=S::DirectGroup::State::ended || !s.active)return 2;
    s.tick(&p,32);
    if(donor.state!=S::DirectGroup::State::ended || s.active || donor.cause!=2 ||
       donor.threads[0]->exit_status!=17 || donor.threads[1]->exit_status!=17)return 3;
    std::cout<<"two yielding groups preserved context and resumed all three workers\n";
}
