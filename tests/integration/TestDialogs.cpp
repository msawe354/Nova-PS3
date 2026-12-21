#include "hle/HLEModule.hpp"
#include "hle/system/MsgDialog.hpp"
#include "hle/system/SysutilCallback.hpp"
#include <cstring>
int main() {
    nova::Ppu cpu(65536);
    cpu.pages.clear();cpu.pages.map(0,65536,7);
    auto& r=cpu.gpr;
    auto call=[&](uint32_t id,uint32_t a=0,uint32_t b=0,uint32_t cb=0) {
        r[3]=a;r[4]=b;r[5]=cb;r[6]=45;r[7]=0;
        auto fn=nova::resolve_hle("cellSysutil",id);
        if(!fn) throw std::runtime_error("Unbound message export");
        fn(cpu);
        return r[3];
    };
    constexpr unsigned open=0x7603d3db,poll=0x189a74da,abort=0x62b0f803,close=0x20543730;
    auto& d=cpu.sysutil.dialog;
    const auto sp=0xf000u,toc=0x7010u,lr=0x1000u;
    r[1]=sp;r[2]=toc;cpu.lr=lr;
    auto finish=[&] {
        if(cpu.lr!=nova::sysutil_return_pc || !cpu.sysutil.dispatch) return false;
        cpu.pc=cpu.lr;
        nova::resume_sysutil(cpu);
        return r[1]==sp && r[2]==toc && cpu.lr==lr && cpu.pc==lr && !r[3] && !cpu.sysutil.dispatch;
    };
    std::memcpy(cpu.memory.data()+128,"Hello",6);
    cpu.store(256,512);cpu.store(260,912);
    if(!call(open,0x30,128) || !call(open,16,0) || !call(open,16,128,65532)) return 1;
    if(call(open,0x191,128,256) || !d || d->text!="Hello" || !call(open,16,128)) return 2;
    if(d->choose(3) || call(poll) || !d || !d->choose(2) || d->choose(1)) return 3;
    if(call(poll)!=2 || d || r[4]!=45 || cpu.pc!=512 || r[2]!=912 || !finish() || call(poll)) return 4;
    if(call(open,0x21,128,256) || d->choose(2) || !d->choose(3) || call(poll)!=3 || !finish()) return 5;
    if(call(open,0x2001,128,256) || call(0x94862702,1,135) || d->progress[1]!=100 ||
       call(0x9d6af72a,0,128) || d->labels[0]!="Hello" || !call(0x7bc2c8a8,2) ||
       call(0x7bc2c8a8,1) || d->progress[1]) return 6;
    cpu.fpr[1]=0;
    if(call(close) || call(poll)!=UINT32_MAX || d || !finish() || !call(abort)) return 7;
    if(call(open,32,128,256) || call(abort) || d || call(poll)) return 8;
    if(call(0xf81eca25,32,128,256) || !d || !d->choose(1) || call(poll)!=1 || !finish()) return 10;
    auto error=nova::resolve_hle("cellSysutil",0x3e22cb4b);
    r[3]=0x80010002;r[4]=256;r[5]=42;r[6]=0;
    error(cpu);
    if(r[3] || !d || !d->text.ends_with("0x80010002") || !d->choose(1) ||
       call(poll)!=1 || r[4]!=42 || !finish()) return 11;
    // Aborting a dialog emits the paired draw event, never its button callback.
    if(call(open,32,128,256) || cpu.sysutil.pending.size()!=1 ||
       cpu.sysutil.pending.front().status!=0x121 || call(abort) ||
       cpu.sysutil.pending.size()!=2 || cpu.sysutil.pending.back().status!=0x122 ||
       cpu.sysutil.pending.back().direct || call(poll) || !cpu.sysutil.pending.empty()) return 12;
    // A guest that neglects to poll cannot grow this producer without bound.
    for(unsigned i=0;i<63;++i)
        if(call(open,32,128) || call(abort)) return 13;
    if(!call(open,32,128) || d || cpu.sysutil.pending.size()!=126 || call(poll) ||
       !cpu.sysutil.pending.empty()) return 14;
    r[3]=102;r[4]=123;
    nova::resolve_hle("cellGame",0xb0a1f8c6)(cpu);
    if(!d || !d->choose(1) || call(poll) || !cpu.sysutil.process_exit) return 9;
}
