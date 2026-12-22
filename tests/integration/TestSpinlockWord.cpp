#include "hle/HLEModule.hpp"
#include "spu/RawSPU.hpp"
#include <iostream>

int main() try {
    using U=uint32_t;
    constexpr U init=0x8c2bb498,lock=0xa285139d,attempt=0x722a0254,unlock=0x5267cb35;
    constexpr U va=0x30000000,phys=65536,offset=256;
    nova::Ppu p(4*phys);
    p.vm.mappings[va]=1;
    p.vm.objects[1]={phys,phys,phys,va,false};
    auto call=[&](U id,uint64_t addr){
        auto fn=nova::resolve_hle("sysPrxForUser",id);
        if(!fn)throw std::runtime_error("missing spinlock import");
        p.gpr[3]=addr;fn(p);return p.gpr[3];
    };
    auto fails=[&](U id,uint64_t addr){
        try{call(id,addr);return false;}
        catch(const std::out_of_range&){return true;}
    };
    auto check=[](bool ok,const char* why){if(!ok)throw std::runtime_error(why);};
    p.store(phys+offset-4,0xabcdef01);p.store(phys+offset+4,0x12345678);
    p.store(phys+offset,0x1111);
    auto ticket=p.reservations.reserve(phys+offset,p.memory);
    p.vm.objects[1].read_only=true;
    for(U id:{init,lock,attempt,unlock}) {
        check(fails(id,0) && fails(id,0xe0000000ull) && fails(id,0x100000000ull) &&
              fails(id,va+1) && fails(id,va+phys) && fails(id,va+offset),
              "invalid pointer or read-only alias accepted");
    }
    check(ticket->valid && !p.threads.reschedule && !p.spin_word && p.load(phys+offset)==0x1111,
          "failed call touched lock, reservation or wait state");
    p.vm.objects[1].read_only=false;call(init,va+offset);
    check(!ticket->valid && !p.load(phys+offset),"initialize did not invalidate backing reservation");
    ticket=p.reservations.reserve(phys+offset,p.memory);
    check(!call(attempt,phys+offset) && p.load(va+offset) && !ticket->valid,
          "claim via physical alias missing");
    check(call(attempt,va+offset)==0x8001000a && !p.threads.reschedule && !p.spin_word,
          "busy try-lock modified scheduler state");
    call(lock,va+offset);check(p.spin_word==va+offset && p.threads.reschedule,"blocking caller was not parked");
    auto raw=std::make_shared<nova::RawSpu>();p.raw_spu[0]=raw;
    raw->write(0,(0x10du<<21)|(21u<<7)|5); // WRCH MFC_Cmd: PUT zero from LS
    raw->reg[5][0]=0x20;raw->mfc.local=offset;raw->mfc.ea=phys+offset;raw->mfc.size=4;
    raw->running=true;unsigned budget=8;
    p.threads.schedule(p,&budget);
    check(!p.spin_word && budget==7 && raw->pc==4 && p.load(va+offset),
          "raw SPU release of the last PPU waiter failed");
    call(unlock,phys+offset);
    check(!p.load(va+offset) && p.load(phys+offset-4)==0xabcdef01 &&
          p.load(phys+offset+4)==0x12345678,"wrong write extent");
    std::cout<<"mapped spin word, protected/invalid pointers, reservation and RAW DMA handoff verified\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
