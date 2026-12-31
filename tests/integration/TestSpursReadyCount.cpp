#include "core/Emulator.hpp"
#include "scheduler/guest/SpursScheduler.hpp"
#include <iostream>
namespace {
void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
using namespace nova;
constexpr uint32_t swap=0x49a3426d,add=0x75211196,cas=0xf1d3552d,group=0x1000,out=0x5000;
struct Fixture {
    Ppu p{0x12000};HybridModuleManager imports;
    Fixture() {
        p.sysutil.scheduler=std::make_shared<SpursScheduler>();
        auto& g=p.sysutil.scheduler->groups[group];g.address=group;
        auto& job=g.workloads[0];job.maximum=1;job.minimum=1;job.priority[0]=1;
        // One grant increments a persistent SPU-local counter exactly once.
        const uint32_t words[]={(0x210u<<21)|(0x8000u<<7)|10, // ila r10,0x8000
            (0x34u<<24)|(10<<7)|11, // lqd r11,0(r10)
            (0x1cu<<24)|(1<<14)|(11<<7)|11, // ai r11,r11,1
            (0x24u<<24)|(10<<7)|11,0}; // stqd r11,0(r10); stop
        for(auto w:words) for(int shift:{24,16,8,0}) job.code.push_back(uint8_t(w>>shift));
        for(auto [stub,nid]:{std::pair{0x400u,swap},{0x404u,add},{0x408u,cas}}) {
            imports.bind(stub,"cellSpurs",nid);p.store(stub,0x4e800020);
        }
    }
    auto& job(){return p.sysutil.scheduler->groups.at(group).workloads.at(0);}
    uint32_t call(uint32_t id,uint32_t a,uint32_t b=0,uint32_t dst=out,uint32_t g=group,uint32_t w=0) {
        // Original guest bl import; then finish via a normal PPU exit syscall.
        const uint32_t stub=id==swap?0x400:id==add?0x404:0x408;
        p.store(0x100,0x48000001u|(stub-0x100));p.store(0x104,0x39600003);p.store(0x108,0x44000002);
        p.gpr[1]=0x4000;p.gpr[3]=g;p.gpr[4]=w;p.gpr[5]=dst;p.gpr[6]=a;p.gpr[7]=b;p.pc=0x100;
        return execute(p,12,&imports);
    }
};
}
int main() try {
    Fixture f;auto& p=f.p;auto& g=p.sysutil.scheduler->groups.at(group);
    p.store(out-4,0x12131415);p.store(out+4,0x778899aa);
    check(!f.call(swap,128) && !p.load(out) && f.job().ready==128,"swap");
    check(!f.call(cas,127,33) && p.load(out)==128 && f.job().ready==128,"CAS mismatch");
    check(!f.call(cas,128,17) && p.load(out)==128 && f.job().ready==17,"CAS match");
    check(!f.call(add,uint32_t(-31)) && p.load(out)==17 && f.job().ready==0,"lower saturation");
    check(!f.call(add,400) && p.load(out)==0 && f.job().ready==255,"upper saturation");
    check(!f.call(add,uint32_t(-3)) && p.load(out)==255 && f.job().ready==252,"negative add");
    for(auto op:{swap,cas,add}) {
        check(f.call(op,0,0,0)==0x80410811 && f.call(op,0,0,out,group+1)==0x80410810,"pointer codes");
        check(f.call(op,0,0,out,group,16)==0x80410802 && f.call(op,0,0,out,group,1)==0x80410805,"workload errors");
        check(f.call(op,0,0,0x20000)==0x8041080d && f.job().ready==252,"failed output changed count");
    }
    check(f.call(swap,256)==0x80410802 && f.call(cas,1,256)==0x80410802 && p.load(out)==255,"bad input changed output");
    f.job().shutdown=true;check(f.call(add,1)==0x8041080f && f.job().ready==252,"shutdown");
    f.job().shutdown=false;check(!f.call(swap,0) && p.load(out)==252,"clear");
    g.workers.resize(1);
    check(!f.call(cas,0,2) && p.load(out)==0,"successful CAS did not expose old count");
    // The synchronous scheduler may have already executed the short workload.
    for(unsigned i=0;i<24;i++) p.sysutil.scheduler->tick(&p);
    check(f.job().ready==0 && f.job().running==0 && !p.sysutil.scheduler->active &&
          g.workers[0].spu.word(0x1c4)==group && g.workers[0].spu.word(0x8000)==2,"CAS failed to dispatch and drain SPU work");
    check(p.load(out-4)==0x12131415 && p.load(out+4)==0x778899aa,"output overwrote neighbors");
    std::cout<<"3 real PPU imports, bounded ready count and two counted SPU dispatches passed\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
