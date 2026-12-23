#include "loader/elf/ELFLoader.hpp"
#include "memory/GuestSpan.hpp"
#include "spu/SPU.hpp"
#include <iostream>

namespace {
using namespace nova;
using M=MemoryManager;
constexpr uint32_t low=0x10000,data=0x10000000,text=0x500,head=64;
// Our own instructions and data, not an SDK or a game binary.
Ppu fixture() {
    Ppu e(0x600);
    e.store(0,0x7f454c46); e.store(4,0x02020100);
    e.store(16,0x00020015); e.store(20,1); e.store(28,data);
    e.store(36,head); e.store(52,0x00400038); e.store(56,7u<<16);
    auto ph=[&](unsigned i,uint32_t type,uint32_t flags,uint32_t pos,
                 uint32_t va,uint32_t files,uint32_t bytes) {
        auto h=head+i*56;
        e.store(h,type); e.store(h+4,flags); e.store(h+12,pos); e.store(h+20,va);
        e.store(h+36,files); e.store(h+44,bytes);
    };
    ph(0,1,4,0x400,data,24,32);  // deliberately out of virtual address order
    ph(1,1,5,text,low,48,48);
    ph(2,0x60000001,0,text+16,low+16,32,32);
    ph(3,1,6,0x440,data+0x80,4,0x20);
    ph(4,1,6,0x444,data+0xa0,4,0x20);
    ph(5,1,6,0x600,0,0,0);
    ph(6,1,5,0x460,data+0x100000,4,8);
    e.store(0x400,low); e.store(0x404,low);
    e.store(text,0x3860002a); e.store(text+4,0x39600003); e.store(text+8,0x44000002);
    e.store(text+16,32); e.store(text+20,0x13bcc5f6); e.store(text+24,0x9000);
    e.store(text+36,0x40000);
    e.store(0x440,0x11223344); e.store(0x444,0xaabbccdd); e.store(0x460,0x60000000);
    return e;
}
void require(bool ok,const char* s) { if(!ok) throw std::runtime_error(s); }
template<class F> void denied(F f) {
    try { f(); } catch(const std::exception&) {return;}
    throw std::runtime_error("unexpected successful access or load");
}
// Build an ordinary open PPC64 ELF that actually calls syscall 330 with the
// documented unrestricted access selector and a guest VA for the result.
void verify_mapper_flags(unsigned flags,uint32_t dst,uint32_t expected) {
    auto src=fixture();
    src.store(head+56+36,0xa0); src.store(head+56+44,0xa0);
    src.store(head+2*56+12,text+0x80); src.store(head+2*56+20,low+0x80);
    std::copy_n(src.memory.data()+text+16,32,src.memory.data()+text+0x80);
    const uint32_t call[]={0x3c601000,0x38800000u|flags,0x38a00000,
                           0x3cc00000u|(dst>>16),0x60c60000u|(dst&0xffff),
                           0x3960014a,0x44000002,0x39600003,0x44000002};
    for(unsigned j=0;j<std::size(call);++j) src.store(text+j*4,call[j]);
    auto cpu=load_elf(src.memory);
    const auto free=cpu.pages.available();
    require(execute(cpu,16)==expected,"mapper return code");
    require(cpu.pages.available()==free,"reserving VA incorrectly consumed RAM");
    if(expected) {
        require(cpu.vm.reservations.empty() && cpu.load(data+0x80)==0x11223344,"failed reservation changed state");
    } else {
        const auto va=cpu.load(dst);
        auto it=cpu.vm.reservations.find(va);
        require(it!=cpu.vm.reservations.end() && it->second.bytes==0x10000000 &&
                it->second.page==((flags&0x400)?1048576u:65536u),"reservation size/page/output");
        denied([&]{cpu.load(va);}); // virtual reservation is not a mapped memory object
    }
}

// A sysutil event invokes the guest's function descriptor; the target is a
// guest instruction address, not an offset in the host's RAM vector.
void verify_sparse_callback() {
    const uint32_t callback=data+0x100000,descriptor=data+0x80,mark=data+0xa0;
    auto e=fixture();
    e.store(head+6*56+36,12);e.store(head+6*56+44,12);
    e.store(0x460,0x90620000); // stw r3,0(r2): event status via descriptor TOC
    e.store(0x464,0x90a20004); // stw r5,4(r2): user data
    e.store(0x468,0x4e800020); // blr
    e.store(text,0x4800000d); // bl +12 (CheckCallback import)
    auto p=load_elf(e.memory);
    auto reg=resolve_hle("cellSysutil",0x9d98afa0);
    auto attach=[&](uint32_t desc) {
        p.gpr[3]=0;p.gpr[4]=desc;p.gpr[5]=0x12345678;reg(p);return p.gpr[3];
    };
    p.store(descriptor,callback);p.store(descriptor+4,mark);
    require(attach(descriptor)==0,"cannot register sparse executable callback");
    for(uint32_t bad:{callback+2,callback+12,data,data+0x40,uint32_t(p.backing(callback,4,M::Read))}) {
        p.store(descriptor+8,bad);
        require(attach(descriptor+8)!=0 && p.sysutil.callbacks[0].descriptor==descriptor,
                "invalid callback accepted or slot changed");
    }
    require(attach(data+0xbc)!=0 && attach(data+0x40)!=0 && p.sysutil.callbacks[0].descriptor==descriptor,
            "short/unmapped descriptor accepted");
    HybridModuleManager mod;mod.bind(low+12,"cellSysutil",0x189a74da);
    const auto sp=p.gpr[1];p.gpr[2]=0xabcd1234;
    p.sysutil.pending.push_back({0x101,0}); // input event for this standalone test only
    require(execute(p,32,&mod)==0 && p.load(mark)==0x101 && p.load(mark+4)==0x12345678 &&
            p.gpr[1]==sp && p.gpr[2]==0xabcd1234 && !p.sysutil.dispatch && p.sysutil.pending.empty(),
            "sparse guest callback did not return through its original linkage");
}

void verify_initial_tls() {
    const unsigned h=head+5*56;
    auto t=fixture();
    // Reuse an empty program-header slot for a static TLS template. Its
    // initialized part is backed by a real read-only high ELF segment.
    t.store(h,7); t.store(h+4,4); t.store(h+12,0x400); t.store(h+20,data);
    t.store(h+36,4); t.store(h+44,32); t.store(h+52,1024);
    // lwz r3,-0x7000(r13); guest process_exit(r3)
    t.store(text,0x806d9000);
    auto cpu=load_elf(t.memory);
    require(cpu.gpr[13]!=0 && cpu.gpr[3]==1,"initial TLS / argc");
    auto block=cpu.gpr[13]-0x7000;
    require(block%1024==0 && cpu.load(block)==low && cpu.load(block+4)==0 &&
            cpu.load(block+28)==0,"aligned TLS image and zero-fill");
    cpu.store(block,42); require(cpu.load(data)==low,"TLS is private, not template");
    require(execute(cpu,3)==42,"ELF guest TLS-relative load");
    // An all-zero template need not be present in a LOAD (e.g. .tbss).
    t.store(h+12,0x600); t.store(h+20,data+0x4000); t.store(h+36,0); t.store(h+52,8);
    auto zero=load_elf(t.memory);
    require(zero.load(zero.gpr[13]-0x7000)==0 && execute(zero,3)==0,".tbss-only TLS");
    auto bad=[&](unsigned off,unsigned value) {
        auto copy=t; copy.store(off,value); denied([&]{load_elf(copy.memory);});
    };
    bad(h+36,4); bad(h+4,6); bad(h+44,65*1024*1024); bad(h+52,24); bad(h+12,0x700);
    bad(head+6*56,7);
}

}
int main() try {
    verify_sparse_callback();
    verify_initial_tls();
    verify_mapper_flags(0x40f,data+0x80,0);
    verify_mapper_flags(0x20f,data+0x80,0);
    verify_mapper_flags(0x400,data+0x80,0);
    verify_mapper_flags(0x40f,data+0x20,0x8001000d);
    verify_mapper_flags(0x40f,data,0x8001000d);
    verify_mapper_flags(0x4ff,data+0x80,0x80010002);
    verify_mapper_flags(0x403,data+0x80,0x80010002);
    auto e=fixture();
    auto p=load_elf(e.memory);
    require(p.pc==low && p.gpr[2]==0 && p.gpr[3]==1 && p.stack_size==0x40000 &&
        p.gpr[1]+0x100==p.stack+p.stack_size && p.load(p.load(p.gpr[4]+4))==0x2f617070,"crt start/stack/argv");
    require(p.memory.size()==64u*1024*1024 && p.image_ranges.size()==4,"sparse image quota");
    require(!p.pages.allows(p.backing(data,4,M::Read),4,M::Read),"backing low alias");
    require(p.pages.available()==p.memory.size()-(1+1+2+4)*65536,"64 KiB RAM accounting");
    require(p.load(data+0x80)==0x11223344 && p.load(data+0x84)==0,"data/BSS");
    p.store(data+0x9c,0x55667788);
    require(p.load(data+0x9e)==0x7788aabb,"adjacent spans");
    require(p.fetch(data+0x100000)==0x60000000 && p.can_fetch(data+0x100000),"sparse executable");
    denied([&]{p.fetch(data);}); denied([&]{p.store(data,0);}); denied([&]{p.load(data+0x20);});
    denied([&]{p.load(data+0x7f);}); denied([&]{p.load(data+0x10000);});
    require(GuestSpan<M::Read>::valid(p,data+0x9e,4) && !GuestSpan<M::Write>::valid(p,data,1),"VFS scatter/gather");
    Spu spu;
    spu.transfer(Spu::Dma::Get,p,data+0x80,0,4);
    require(spu.ls[0]==0x11 && spu.ls[3]==0x44,"SPU DMA read");
    denied([&]{spu.transfer(Spu::Dma::Put,p,data,0,4);});
    // Guest strlen may traverse adjacent ranges but must never look into
    // inaccessible padding to find a terminator, even within one host page.
    auto length=resolve_hle("sys_libc",0x2f45d39c);
    p.store(data+0x9c,0x41424344); p.store(data+0xa0,0x58595a00);
    p.gpr[3]=data+0x9c; length(p); require(p.gpr[3]==7,"length across ranges");
    p.store(data+0xbc,0x41424344); p.gpr[3]=data+0xbc;
    denied([&]{length(p);});
    require(execute(p,3)==42,"guest execution");
    // Keep existing direct SysV entry behavior when code is at e_entry.
    e.store(28,low);
    require(load_elf(e.memory).gpr[1]==0,"direct entry changed");
    auto bad=[&](uint32_t off,uint32_t v) {
        auto copy=fixture(); copy.store(off,v); denied([&]{load_elf(copy.memory);});
    };
    bad(0x404,low+4); bad(0x40c,1); bad(text+20,0); bad(28,data+12);
    bad(head+2*56,0); bad(head+2*56+12,text+12); bad(head+36,8);
    bad(head+4,6); bad(text+36,0xfffffff0); bad(head+5*56+36,4);
    bad(head+3*56+20,data+4); bad(head+3*56+44,65*1024*1024);
    bad(head+6*56+20,0x30000000); bad(head+6*56+16,0xffffffff);
    auto over=fixture(); over.store(head+6*56+44,64*1024*1024);
    denied([&]{load_elf(over.memory);}); // exceeds remaining actual RAM
    auto invalid=fixture(); invalid.store(0x400,data+0x100004); invalid.store(0x404,data+0x100004);
    denied([&]{load_elf(invalid.memory);}); // executable segment's zero-fill is not file-backed entry
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n'; return 1;}
