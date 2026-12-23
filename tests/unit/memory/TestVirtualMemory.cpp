#include "kernel/LV2Kernel.hpp"
#include "hle/HLEModule.hpp"
#include "filesystem/VFSFileTable.hpp"
int main() {
    nova::Ppu cpu(3*65536);
    cpu.pages.clear();
    cpu.pages.map(0,4096,6);
    cpu.pages.map(65536,16,5);
    nova::Lv2 kernel;
    cpu.gpr[11]=47; cpu.gpr[3]=1; cpu.gpr[4]=750;
    kernel.dispatch(cpu);
    if(cpu.gpr[3]) return 28;
    cpu.gpr[11]=48; cpu.gpr[3]=1; cpu.gpr[4]=128;
    kernel.dispatch(cpu);
    if(cpu.gpr[3] || cpu.load(128)!=750) return 29;
    cpu.gpr[11]=145; cpu.gpr[3]=128; cpu.gpr[4]=136;
    kernel.dispatch(cpu);
    if(cpu.gpr[3] || !cpu.load(132) || cpu.load(136) || cpu.load(140)>=1000000000) return 25;
    cpu.store(128,123);
    cpu.gpr[3]=128; cpu.gpr[4]=4092;
    kernel.dispatch(cpu);
    if(!cpu.gpr[3] || cpu.load(128)!=123) return 26;
    cpu.gpr[11]=144; cpu.gpr[3]=128; cpu.gpr[4]=132;
    kernel.dispatch(cpu);
    if(cpu.gpr[3] || int32_t(cpu.load(128))>840 || int32_t(cpu.load(128))< -720) return 27;
    auto call=[&](unsigned nr,unsigned a,unsigned out=128) {
        auto& r=cpu.gpr;
        r[11]=nr; r[3]=a; r[4]=0x200; r[5]=out;
        kernel.dispatch(cpu);
        return r[3];
    };
    if(call(352,64) || cpu.load(64)!=3*65536 || cpu.load(68)!=65536) return 8;
    if(!call(348,65536,65536) || !call(348,1)) return 1;
    if(call(348,65536) || cpu.load(128)!=131072) return 2;
    if(!call(348,65536)) return 3;
    if(call(352,64) || cpu.load(68)) return 9;
    auto ptr=cpu.load(128);
    if(cpu.pages.release(ptr)) return 10;
    cpu.store(ptr,127);
    if(cpu.pages.allows(ptr,4,nova::MemoryManager::Execute)) return 4;
    if(call(349,ptr) || !call(349,ptr)) return 5;
    if(cpu.pages.allows(ptr,1,nova::MemoryManager::Read)) return 6;
    if(call(348,65536) || cpu.load(ptr)!=0) return 7;
    auto reserve=[&](uint64_t size,uint64_t align,unsigned out=64) {
        auto& r=cpu.gpr;
        r[11]=330; r[3]=size; r[4]=0x400; r[5]=align; r[6]=out;
        kernel.dispatch(cpu);
        return r[3];
    };
    auto free=cpu.pages.available();
    if(!reserve(1,0) || !reserve(0x20000000,0,4095) || !cpu.vm.reservations.empty()) return 11;
    if(reserve(0x20000000,0) || cpu.load(64)!=0x30000000) return 12;
    if(cpu.pages.available()!=free || cpu.pages.allows(cpu.load(64),1,nova::MemoryManager::Read)) return 13;
    if(reserve(0x10000000,0x20000000) || cpu.load(64)!=0x60000000) return 14;
    if(!reserve(0x90000000,0) || call(331,0x30000000) || !call(331,0x30000000)) return 15;
    if(reserve(0x20000000,0) || cpu.load(64)!=0x30000000) return 16;
    nova::Ppu guest(4<<20);
    guest.pages.clear();
    guest.pages.map(0,65536,7);
    auto& r=guest.gpr;
    r[11]=330; r[3]=0x20000000; r[4]=0x400; r[6]=128;
    kernel.dispatch(guest);
    auto base=guest.load(128);
    auto invoke=[&](uint32_t nid,uint64_t a,uint64_t b=0,uint64_t c=0) {
        r[3]=a; r[4]=b; r[5]=c;
        nova::resolve_hle("sysPrxForUser",nid)(guest);
        return r[3];
    };
    auto before=guest.pages.available();
    if(invoke(0xb257540b,1<<20,0x400,132)) return 17;
    auto id=guest.load(132);
    if(invoke(0xdc578057,base,id,0x40000) || !invoke(0x409ad939,id)) return 18;
    guest.store(base,0xabcdef12);
    nova::Spu s;
    s.transfer(nova::Spu::Dma::Get,guest,base,0,16);
    if(s.word(0)!=0xabcdef12 || guest.pages.allows(1<<20,4,nova::MemoryManager::Read)) return 19;
    r[11]=331; r[3]=base; kernel.dispatch(guest);
    if(!r[3] || invoke(0x4643ba6e,base,136) || guest.load(136)!=id) return 20;
    try {guest.load(base);return 21;} catch(const std::out_of_range&) {}
    if(invoke(0xdc578057,base+(1<<20),id,0x80000) || guest.load(base+(1<<20))!=0xabcdef12) return 22;
    try {guest.store(base+(1<<20),0);return 24;} catch(const std::out_of_range&) {}
    if(invoke(0x4643ba6e,base+(1<<20),136) || invoke(0x409ad939,id) ||
       guest.pages.available()!=before) return 23;

    // Adjacent virtual ranges, reversed physical order. A failed PUT
    // into the second mapping must leave the first mapping unchanged.
    auto boundary=base+(1<<20);
    if(invoke(0xb257540b,1<<20,0x400,132) || invoke(0xb257540b,1<<20,0x400,136)) return 25;
    auto upper=guest.load(132),lower=guest.load(136);
    if(invoke(0xdc578057,base,lower,0x40000) || invoke(0xdc578057,boundary,upper,0x80000)) return 26;
    guest.store(boundary-4,0x12345678);
    std::fill_n(s.ls.begin(),16384,0x55);
    try {s.transfer(nova::Spu::Dma::Put,guest,boundary-7296,0,16384);return 27;}
    catch(const std::out_of_range&) {}
    if(guest.load(boundary-4)!=0x12345678 || invoke(0x4643ba6e,boundary,140)) return 28;
    try {s.transfer(nova::Spu::Dma::Get,guest,boundary-7296,0,16384);return 29;}
    catch(const std::out_of_range&) {}
    if(s.ls[0]!=0x55 || invoke(0xdc578057,boundary,upper,0x40000)) return 30;
    guest.store(boundary,0xabcdef01);
    s.transfer(nova::Spu::Dma::Get,guest,boundary-7296,0,16384);
    if(s.word(7292)!=0x12345678 || s.word(7296)!=0xabcdef01) return 31;
    s.ls[7295]=0x99;s.ls[7296]=0x88;
    s.transfer(nova::Spu::Dma::Put,guest,boundary-7296,0,16384);
    if(guest.load(boundary-4)!=0x12345699 || guest.load(boundary)!=0x88cdef01) return 32;
    guest.sysutil.files=std::make_shared<nova::DiscFileTable>();
    auto& file=guest.sysutil.files->slots[0];
    file.flags=2;
    file.buffer=std::make_shared<nova::DiscFileTable::Buffer>();
    auto io=[&](unsigned nid) {
        r[3]=3;r[4]=boundary-4;r[5]=8;r[6]=160;
        nova::resolve_hle("cellFs",nid)(guest);
        return r[3];
    };
    if(io(0xecdcf2ab) || file.pos!=8 || guest.load(164)!=8) return 33;
    guest.store(boundary-4,0);guest.store(boundary,0);file.pos=0;
    if(io(0x4d5ff8e2) || guest.load(boundary-4)!=0x12345699 ||
       guest.load(boundary)!=0x88cdef01) return 34;
    auto at=[&](uint64_t pos,uint32_t dst,uint64_t len,uint32_t count) {
        r[3]=3;r[4]=pos;r[5]=dst;r[6]=len;r[7]=count;
        nova::resolve_hle("sys_fs",0x0d5b4a14)(guest);return r[3];
    };
    guest.store(512,0);guest.store(516,0);
    if(at(0,512,8,boundary-4) || file.pos!=8 || guest.load(boundary-4) ||
       guest.load(boundary)!=8 || guest.load(512)!=0x12345699 || guest.load(516)!=0x88cdef01) return 43;
    if(at(0,boundary-4,8,448) || file.pos!=8 || guest.load(448) || guest.load(452)!=8 ||
       guest.load(boundary-4)!=0x12345699 || guest.load(boundary)!=0x88cdef01) return 44;
    // A directory record and its byte count are ordinary guest output buffers,
    // even when their virtual neighbours are separate physical allocations.
    auto& directory=guest.sysutil.files->slots[1];
    directory.entries.emplace(nova::DiscFileTable::File::Entries{{"open",false},{"dir",true}});
    auto readdir=[&](uint32_t out,uint32_t count) {
        r[3]=4;r[4]=out;r[5]=count;
        nova::resolve_hle("cellFs",0x5c74903d)(guest);
        return r[3];
    };
    if(readdir(boundary-4,448) || directory.pos!=1 || guest.load(448) || guest.load(452)!=258 ||
       guest.load(boundary-4)!=0x02046f70 || guest.load(boundary)!=0x656e0000) return 38;
    if(readdir(512,boundary-4) || directory.pos!=2 || guest.load(boundary-4) ||
       guest.load(boundary)!=258 || guest.load(512)!=0x01036469 || guest.load(516)!=0x72000000) return 39;
    guest.store(512,0xa1b2c3d4);
    if(readdir(512,boundary-4) || directory.pos!=2 || guest.load(boundary-4) || guest.load(boundary) ||
       guest.load(512)!=0xa1b2c3d4) return 40;

    guest.sysutil.np.loaded=true;
    auto np=[&](unsigned nid,uint32_t a,uint32_t b=0){
        r[3]=a;r[4]=b;
        nova::resolve_hle("sceNp",nid)(guest);
        return r[3];
    };
    if(np(0xbd28fdbf,16384,boundary-8192) || np(0xa7bff757,boundary+16) ||
       guest.load(boundary+16)!=UINT32_MAX || np(0x4885aa18,0)) return 36;
    guest.store(boundary-4,0);file.pos=0;
    if(invoke(0x4643ba6e,boundary,140) || io(0x4d5ff8e2)!=0x8001000d ||
       file.pos || guest.load(boundary-4) || io(0xecdcf2ab)!=0x8001000d ||
       file.pos || file.buffer->at(0)!=0x12) return 35;
    if(np(0xbd28fdbf,16384,boundary-8192)!=0x8002aa03 || guest.sysutil.np.pool) return 37;
    guest.store(512,0x10203040);guest.store(448,0x11223344);guest.store(452,0x55667788);
    if(at(1,512,4,boundary-4)!=0x8001000d || file.pos || guest.load(512)!=0x10203040) return 45;
    if(at(1,boundary-4,6,448)!=0x8001000d || file.pos || guest.load(448)!=0x11223344 ||
       guest.load(452)!=0x55667788) return 46;
    directory.pos=0;guest.store(512,0x10203040);guest.store(448,0x11223344);guest.store(452,0x55667788);
    if(readdir(512,boundary-4)!=0x8001000d || directory.pos || guest.load(512)!=0x10203040) return 41;
    if(readdir(boundary-4,448)!=0x8001000d || directory.pos || guest.load(448)!=0x11223344 ||
       guest.load(452)!=0x55667788) return 42;
}
