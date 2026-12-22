#include "core/Emulator.hpp"
#include "hle/system/MsgDialog.hpp"
#include "kernel/LV2Kernel.hpp"
#include <iostream>

namespace {
constexpr uint32_t poll_pc=512,cb=256,count=768,marks=784;
uint32_t stw(unsigned reg,unsigned base,unsigned offset) {
    return (36u<<26)|(reg<<21)|(base<<16)|offset;
}
uint32_t lwz(unsigned reg,unsigned base,unsigned offset) {
    return (32u<<26)|(reg<<21)|(base<<16)|offset;
}
uint32_t addi(unsigned dest,unsigned src,unsigned imm) {
    return (14u<<26)|(dest<<21)|(src<<16)|imm;
}
uint32_t bl(unsigned from,unsigned to) {return 0x48000001u|((to-from)&0x03fffffcu);}
void check(bool ok,const char* error) {if(!ok) throw std::runtime_error(error);}
}
int main(int argc,char** argv) try {
    const std::string_view mode=argc==2?argv[1]:"direct";
    const bool mapped=mode=="mapped" || mode=="edge";
    check(argc<=2 && (mapped || mode=="direct"),"bad fixture mode");
    nova::Ppu p(mapped?4u<<20:65536);
    uint32_t stack=0xf000;
    if(mapped) {
        // Set up a normal LV2 mapping with an open, anonymous guest allocation.
        p.pages.clear();p.pages.map(0,65536,7);
        nova::Lv2 k;
        auto& r=p.gpr;
        r[11]=330;r[3]=0x10000000;r[4]=0x400;r[5]=0;r[6]=96;k.dispatch(p);
        check(r[3]==0,"reserve virtual range");
        const auto base=p.load(96);
        r[3]=1<<20;r[4]=0x400;r[5]=100;
        nova::resolve_hle("sysPrxForUser",0xb257540b)(p);
        check(r[3]==0,"allocate anonymous backing");
        r[3]=base;r[4]=p.load(100);r[5]=0x40000;
        nova::resolve_hle("sysPrxForUser",0xdc578057)(p);
        check(r[3]==0,"map stack backing");
        stack=base+(mode=="edge"?0:0xf000);
        p.store(stack+48,0xa5a5a5a5); // first byte after caller's TOC spill
        if(mode=="mapped") p.store(stack-132,0xbabacaca); // before callback frame
    }
    nova::HybridModuleManager modules;
    modules.bind(poll_pc,"cellSysutil",0x189a74da);
    p.gpr[1]=stack;
    p.gpr[2]=0x1357246870001234ull;
    p.store(poll_pc,0x4e800020);
    p.store(64,bl(64,poll_pc));
    p.store(68,stw(3,0,720));p.store(72,stw(2,0,724));
    p.store(76,addi(3,0,42));p.store(80,addi(11,0,3));p.store(84,0x44000002);
    unsigned at=cb;
    auto emit=[&](uint32_t w){p.store(at,w);at+=4;};
    emit(lwz(7,0,count));
    emit((21u<<26)|(7<<21)|(8<<16)|(4<<11)|(27<<1)); // slwi r8,r7,4
    emit(addi(8,8,marks));
    emit(stw(3,8,0));emit(stw(4,8,4));emit(stw(5,8,8));emit(stw(2,8,12));
    emit(addi(7,7,1));emit(stw(7,0,count));
    // A guest callback re-enters CheckCallback. Preserve its LR while
    // checking that the nested call does not re-deliver outer events.
    emit(0x7d2802a6); // mflr r9
    emit(0xf9210010); // std r9,16(r1)
    emit(bl(at,poll_pc));
    emit(0xe9210010); // ld r9,16(r1)
    emit(0x7d2803a6); // mtlr r9
    emit(0x4e800020); // blr
    auto reg=nova::resolve_hle("cellSysutil",0x9d98afa0);
    for(auto [slot,descriptor,toc,data]:{
        std::array<unsigned,4>{0,144,100,10},{2,152,200,20}}) {
        p.store(descriptor,cb);p.store(descriptor+4,toc);
        p.gpr[3]=slot;p.gpr[4]=descriptor;p.gpr[5]=data;reg(p);
        check(p.gpr[3]==0,"valid callback registration failed");
    }
    p.gpr[3]=2;p.gpr[4]=UINT32_MAX;reg(p);
    check(p.gpr[3]!=0 && p.sysutil.callbacks[2].descriptor==152,"invalid registration replaced slot");
    p.store(160,cb);p.store(164,300);
    std::memcpy(p.memory.data()+175,"Synthetic dialog",17);
    p.gpr[3]=16;p.gpr[4]=175;p.gpr[5]=160;p.gpr[6]=30;p.gpr[7]=0;
    nova::resolve_hle("cellSysutil",0x7603d3db)(p);
    check(!p.gpr[3] && p.sysutil.dialog && p.sysutil.dialog->choose(2),"dialog open or response failed");
    p.pc=64;
    check(nova::execute(p,180,&modules)==42,"guest did not return through callback chain");
    check(p.load(stack+40)==0x13572468 && p.load(stack+44)==0x70001234,
          "guest linkage spill lost a word or reversed its byte order");
    if(mode=="edge") {
        // r1+40 is writable but there is no room for the callback frame below r1.
        check(p.load(720)==0x8002b102 && !p.load(count) && p.gpr[1]==stack &&
              p.load(stack+48)==0xa5a5a5a5,"short stack was entered or caller changed");
        return 0;
    }
    if(mapped) {
        check(!p.load(stack-128) && p.load(stack-124)==stack,"virtual stack back chain");
        check(p.load(stack-132)==0xbabacaca && p.load(stack+48)==0xa5a5a5a5,
              "callback wrote outside frame or caller linkage");
    }
    check(!p.sysutil.dialog && p.sysutil.pending.empty() && !p.sysutil.dispatch,
          "completed callback batch was not drained");
    check(p.load(count)==5,"callback duplicated or omitted");
    const std::array<std::array<unsigned,4>,5> expected={{{0x121,0,10,100},{0x121,0,20,200},
      {2,30,0,300},{0x122,0,10,100},{0x122,0,20,200}}};
    for(unsigned i=0;i<expected.size();++i) for(unsigned j=0;j<4;++j)
        check(p.load(marks+i*16+4*j)==expected[i][j],"out-of-order callback or wrong guest arguments");
    check(p.load(720)==0 && p.load(724)==0x70001234 && p.gpr[1]==stack,
          "outer HLE return status, TOC or stack was overwritten");
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
