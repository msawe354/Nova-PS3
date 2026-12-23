#include "core/Emulator.hpp"
#include "rsx/RSXContext.hpp"
#include "rsx/display/UniformScanout.hpp"
#include <vector>
#include <iostream>

namespace {
void check(bool ok,const char* message) {if(!ok) throw std::runtime_error(message);}
constexpr uint32_t count=0x400,bcount=0x404,entry=0x100;
struct Display {
    nova::Ppu p{2*65536};
    nova::rsx::Context& c;
    Display():c(*(p.sysutil.gcm.context=std::make_shared<nova::rsx::Context>())) {
        c.base=0x2000;
        p.vm.objects.emplace(0,nova::VirtualAddressSpace::Object{65536,65536,65536,c.local});
        p.vm.mappings.emplace(c.local,0);
        p.gpr[1]=0xf000;
        p.pc=entry;
        c.buffers[0]={0,4,1,1};
        c.pending=0;
        c.flip_handler=0x380;
        for(auto [descriptor,callback,counter]:{
            std::array<uint32_t,3>{0x380,0x300,count},{0x388,0x310,bcount}}) {
            p.store(descriptor,callback);
            p.store(callback,0x81000000|counter);   // lwz r8,counter(0)
            p.store(callback+4,0x39080001);         // addi r8,r8,1
            p.store(callback+8,0x91000000|counter); // stw r8,counter(0)
            p.store(callback+12,0x4e800020);        // blr
        }
    }
    void tick(uint64_t t) {
        nova::rsx::service_display(p,t);
        if(!c.interrupted) return;
        for(unsigned i=0;i<4;++i) p.step();
        check(p.pc==nova::rsx::callback_return,"guest handler did not return");
        nova::rsx::service_display(p,0);
        check(p.pc==entry && !c.interrupted,"flip handler corrupted the interrupted context");
    }
};
}

int main() try {
    for(unsigned n=0;n<=48;++n) {
        std::vector<uint8_t> pixels(4*n);
        for(size_t b=0;b<pixels.size();++b) pixels[b]=uint8_t(57*(b%4));
        check(nova::rsx::uniform_scanout(pixels),"constant scanout classified as varied");
        for(auto& channel:pixels) {
            channel^=1;
            check(nova::rsx::uniform_scanout(pixels)==(n==1),"single-channel variation misclassified");
            channel^=1;
        }
        pixels.push_back(0);
        check(!nova::rsx::uniform_scanout(pixels),"partial scanout pixel");
    }
    {
        Display d;
        auto& c=d.c;
        auto& p=d.p;
        c.vblank_handler=0x388;
        d.tick(1000);
        d.tick(17666);
        check(c.pending==0 && !p.load(count) && !p.load(bcount),"VSYNC flip or vblank fired early");
        d.tick(17667); // VBlank and queued flip, vblank handler has priority.
        d.tick(17667); // The flip handler is delivered once after the vblank handler.
        d.tick(17667);
        check(c.front==0 && c.pending==UINT32_MAX && p.load(count)==1 && p.load(bcount)==1,
              "duplicate callback at the same vblank, or missing flip");
        c.pending=0;
        d.tick(17668);
        d.tick(34333);
        check(p.load(count)==1 && p.load(bcount)==1 && c.pending==0,
              "the next flip was completed before its own vblank");
        d.tick(34334);
        d.tick(34334);
        d.tick(34334);
        check(p.load(count)==2 && p.load(bcount)==2,"second vblank or flip was lost or duplicated");
    }
    for(unsigned budget:{64,515}) {
        Display d;
        auto& p=d.p;
        // Fewer than 512 instructions, sleeping past an already scheduled
        // virtual vblank. At budget=515 the two poll causes also coincide.
        d.c.next_vblank=nova::thread_clock()+500;
        p.store(entry,0x38600fa0);   // li r3,4000 (microseconds)
        p.store(entry+4,0x3960008d); // li r11,141 (sys_timer_usleep)
        p.store(entry+8,0x44000002);// sc
        p.store(entry+12,0x39600003);
        p.store(entry+16,0x44000002);
        const auto started=nova::thread_clock();
        nova::RuntimeStats stats;
        check(nova::execute(p,budget,nullptr,&stats)==0,"guest sleep status not preserved across callback");
        check(nova::thread_clock()>=started+4000 && !p.deadline,"cooperative sleep returned early");
        check(p.load(count)==1 && stats.display_polls==1,
              "RSX not polled once when the timer and instruction checkpoints met");
    }
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
