#include "core/Emulator.hpp"
#include "hle/input/PadInput.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void check(bool b,const char* message) {if(!b) throw std::runtime_error(message);}
}
int main() try {
    // Drive the same raw-stick conversion as Windows through the real HLE report path.
    nova::Ppu p(4096); nova::PadSample sample;constexpr unsigned dst=0x200;
    nova::set_pad_sampler(p,[&](unsigned i,nova::PadSample& out){out=sample;return i==0;});
    auto call=[&](unsigned nid,unsigned a=0,unsigned b=0) {
        p.gpr[3]=a;p.gpr[4]=b;nova::resolve_hle("sys_io",nid)(p);
        check(!p.gpr[3],"unexpected pad error");
    };
    auto get=[&] {call(0x8b72cda1,0,dst);return p.load(dst);};
    call(0x1cf98800,1);
    check(get()==8 && p.load(dst+16)==0x00800080,"first report not neutral");
    // Moderate movement inside both circles is not a new guest input event.
    nova::xinput_sticks(sample,4000,-5000,6000,2000,{7849,8689});
    check(get()==0,"center jitter created a guest event");
    nova::xinput_sticks(sample,8500,0,8500,0,{7849,8689});
    check(get()==8 && p.load(dst+12)==0x00800080 && (p.load(dst+16)>>16)>128,
          "per-stick thresholds did not separate the two reports");
    check(get()==0,"identical filtered report was repeated");
    sample.d1=8;sample.lt=75; // Filtering must never consume a button or trigger.
    nova::xinput_sticks(sample,0,0,0,0,{7849,8689});
    check(get()==8 && p.load(dst+8)==0x00080000 && sample.lt==75 && p.load(dst+16)==0x00800080,
          "return to center or independent digital input lost");
    for(auto opt:{static_cast<const char*>(nullptr),"","0","99x","100","-1","256"," 20"}) {
        auto z=nova::xinput_deadzone(opt);check(!z.left&&!z.right,"invalid/disabled option changed baseline");
    }
    auto z=nova::xinput_deadzone("auto");check(z.left==7849 && z.right==8689,"XInput recommended radii");
    z=nova::xinput_deadzone("25");check(z.left==8192 && z.right==8192,"quarter radius");
    nova::xinput_sticks(sample,20480,0,-32768,0,z);
    check(sample.lx==192 && sample.ly==128 && !sample.rx,"cardinal interpolation/end point");
    nova::xinput_sticks(sample,7000,7000,8192,0,z);
    check(sample.lx>128 && sample.ly<128 && sample.rx==128,"deadzone is not circular or inclusive");
    nova::xinput_sticks(sample,0,32767,0,-32768,z);
    check(sample.ly==0 && sample.ry==255,"vertical endpoints");
    // The off path is the existing conversion for every signed 16-bit input.
    for(int i=-32768;i<=32767;++i) {
        auto v=static_cast<int16_t>(i);nova::xinput_sticks(sample,v,v,v,v,{});
        check(sample.lx==nova::pad_axis(v,false) && sample.rx==sample.lx &&
              sample.ly==nova::pad_axis(v,true) && sample.ry==sample.ly,"disabled path changed");
    }
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
