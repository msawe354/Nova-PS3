#include "scheduler/guest/SpursScheduler.hpp"
#include <iostream>
namespace {
using U=uint32_t;
void require(bool v,const char* why) { if(!v) throw std::runtime_error(why); }
struct Program {
    nova::Spu& s; U end{};
    void emit(U op){auto pos=end;end+=4;for(int i=0;i<4;i++) s.ls[pos+i]=op>>(24-8*i);}
    void wr(U ch,U r){emit((0x10du<<21)|(ch<<7)|r);}
    void rd(U ch,U r){emit((0xdu<<21)|(ch<<7)|r);}
    void run(nova::Ppu& p){for(int i=0;i<150 && s.pc<end;i++){s.step(&p);if(s.waiting) break;}}
    void issue(U lsa,U addr,U size,U tag,U cmd) {
        // Temporaries are independently initialized by the fixture; MFC still
        // obtains every argument through the guest's real WRCH instructions.
        U n=U(32+blocks++*5);require(n+4<128,"fixture register budget");
        s.reg[n][0]=lsa;s.reg[n+1][0]=addr;s.reg[n+2][0]=size;s.reg[n+3][0]=tag;s.reg[n+4][0]=cmd;
        wr(16,n);wr(18,n+1);wr(19,n+2);wr(20,n+3);wr(21,n+4);
    }
    unsigned blocks{};
};
}
int main() try {
    nova::Ppu p(4096);p.sysutil.scheduler=std::make_shared<nova::SpursScheduler>();
    auto& groups=p.sysutil.scheduler->groups;
    auto& decoy=groups[0x200].workers;decoy.resize(2);
    auto& group=groups[0x800].workers;group.resize(2);
    for(unsigned i=0;i<2;++i){group[i].id=100+i;decoy[i].id=200+i;}
    Program from{group[0].spu},to{group[1].spu};auto& tx=from.s;auto& rx=to.s;
    constexpr U peer=0xf0100000,s1=peer+0x5400c,s2=peer+0x5c00c;
    // SNR1 combines bitfields; SNR2 overwrites. Exact BE source word is
    // deliberately surrounded by distinguishable words.
    rx.signals.config=1;
    tx.store_quad(0x800,{0xf1e2d3c4,0xaa221122,0x55667788,0x20});
    tx.store_quad(0x810,{0x98765432,0x76341230,0x19283746,0x0a});
    rx.reg[3][0]=0x300;to.wr(1,3);to.rd(3,7);to.rd(0,8);to.run(p);
    require(rx.waiting && rx.pc==4,"receiver should initially wait on SNR1");
    from.issue(0x80c,s1,4,1,0xa0);from.issue(0x81c,s1,4,2,0xa0);from.run(p);to.run(p);
    require(rx.reg[7][0]==42 && rx.reg[8][0]==0x200 && !decoy[1].spu.signals.pending[0] &&
            !tx.signals.pending[0],"wrong BE payload, event or peer group");
    to.wr(2,3);to.run(p);

    tx.store_quad(0x900,{0x80000010,0x100,0x10,0x200}); // two PUTL elements, first requests ACK
    tx.store_quad(0xa00,{1,2,3,4});tx.store_quad(0xa10,{0x1234,6,7,8});
    from.issue(0xa00,0x900,16,3,0x24);from.issue(0x80c,s1,4,3,0xa2); // same tag F
    from.issue(0x80c,s2,4,3,0xa1);from.issue(0x81c,s2,4,3,0xa0); // B orders younger plain
    from.issue(0x81c,s1,4,4,0xa0);from.run(p); // independent tag may pass
    require(p.load(0x100)==1 && !p.load(0x200) && rx.signals.pending[0]==10 && !rx.signals.pending[1],
            "same-tag ordering or independent tag progress broken");
    to.rd(3,9);to.rd(4,10);to.run(p);
    require(rx.waiting && rx.reg[9][0]==10,"target did not block for delayed SNR2");
    tx.reg[3][0]=3;from.wr(26,3);from.run(p);to.run(p);
    require(p.load(0x200)==0x1234 && rx.reg[10][0]==10 && rx.signals.pending[0]==32 &&
            !rx.signals.pending[1] && !decoy[1].spu.events,"DMA list ACK did not publish ordered peer signals");

    auto invalid=[&](U lsa,U addr,U size) {
        tx.mfc.local=lsa;tx.mfc.ea=addr;tx.mfc.size=size;tx.mfc.tag=1;
        nova::Spu::Quad cmd{0xa0};try{tx.channel_op(&p,0x10d,21,cmd);} catch(const std::exception&){return true;}return false;
    };
    require(invalid(0x800,s1,4) && invalid(0x80c,s1,8) && invalid(0x80c,s1+4,4) &&
            invalid(0x4000c,s1,4) && invalid(0x80c,s1+0x100000,4) &&
            !decoy[1].spu.events && rx.signals.pending[0]==32,"invalid signal changed a peer");
    std::cout<<"two SPU programs: group-isolated BE signals, OR/overwrite, F/B and DMA ACK passed\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
