#include "audio/AudioTiming.hpp"
#include "hle/HLEModule.hpp"
#include "kernel/LV2Kernel.hpp"
#include <fstream>
#include <iostream>
#include <string_view>

namespace {
constexpr uint32_t denied=0x80010005, busy=0x8001000a, timed_out=0x8001000b, canceled=0x80010013;
constexpr uint32_t create=0x04af134e, attach=0x377e0cd9, detach=0xff3626fd;
void require(bool ok,const char* error) {if(!ok) throw std::runtime_error(error);}

void queue_test() {
    nova::Ppu p(3*65536);
    auto& a=p.sysutil.audio;
    a.loaded=a.initialized=true;
    auto audio=[&](uint32_t nid,uint64_t x,uint64_t y=0) {
        p.gpr[3]=x;p.gpr[4]=y;
        auto fn=nova::resolve_hle("cellAudio",nid);
        require(bool(fn),"audio HLE missing");
        fn(p);
        return p.gpr[3];
    };
    require(audio(create,128,128)!=0 && !p.load(128),"overlapping queue outputs accepted");
    require(audio(create,128,136)==0 && audio(create,160,168)==0,"queue creation failed");
    auto id=p.load(128),other=p.load(160);
    auto key=(uint64_t(p.load(136))<<32)|p.load(140);
    require(id && other!=id && key && audio(attach,key)==0,"queue registration failed");

    a.ports[0]={65536,2,8,8*2048,1.f,1000,0,0};
    const auto waiter=[&](uint32_t queue,uint64_t deadline=UINT64_MAX) {
        nova::ThreadState t;
        t.queue_wait=queue;t.queue_until=deadline;t.gpr[4]=99;
        return t;
    };
    auto main=waiter(id),isolated=waiter(other),early=waiter(id,6333);
    p.store(65536+128,0x3f800000);
    nova::advance_audio(p,6333);
    require(nova::next_audio_block(p)==6334 && p.event_queues.waiting(main,6333) &&
            p.load(65536+128)==0x3f800000 && main.gpr[4]==99,"false wake before a complete block");
    nova::advance_audio(p,6334);
    require(!p.event_queues.waiting(early,6334) && early.gpr[3]==timed_out && early.gpr[4]==99,
            "event overtook a previously expired timeout");
    require(!p.event_queues.waiting(main,6334) && main.gpr[3]==0 && main.gpr[4]==key &&
            !p.load(65536+128) && p.load(65536+4)==1,"event preceded consumption or returned bad registers");
    require(p.event_queues.waiting(isolated,6334),"unsubscribed queue received an audio event");
    main=waiter(id);
    nova::advance_audio(p,6334);
    require(p.event_queues.waiting(main,6334),"one block woke a thread twice");

    p.store(65536+128+2048,0xbf800000); // Refill the slot released by the new read index.
    nova::advance_audio(p,11667);
    require(!p.event_queues.waiting(main,11667) && p.load(65536+4)==2 &&
            !p.load(65536+128+2048),"refilled PCM block was not consumed");
    nova::advance_audio(p,33000); // A slow consumer gets one pending wake, not a stale burst.
    main=waiter(id);
    require(!p.event_queues.waiting(main,33000),"no bounded catch-up event");
    main=waiter(id);
    require(p.event_queues.waiting(main,33000),"catch-up generated a backlog of stale wakes");
    nova::advance_audio(p,38334);
    p.gpr[3]=id;
    require(!p.event_queues.syscall(p,133) && p.event_queues.waiting(main,38334),
            "drain failed to remove an already pending notification");
    require(audio(detach,key)==0 && !p.event_queues.has_audio_subscribers(),"detach failed");
    nova::advance_audio(p,50000);
    require(p.event_queues.waiting(main,50000),"detached queue generated a new wake");

    p.gpr[3]=id;p.gpr[5]=0;
    require(!p.event_queues.syscall(p,130) && p.queue_wait==id && p.queue_until==UINT64_MAX &&
            p.threads.reschedule,"zero timeout must block without inventing a deadline");
    p.threads.other.emplace(2,static_cast<nova::ThreadState&>(p));
    p.queue_wait=0;
    p.gpr[3]=id;p.gpr[4]=0;
    require(p.event_queues.syscall(p,129)==busy,"normal destroy discarded a waiter");
    p.gpr[4]=1;
    require(p.event_queues.syscall(p,129)==0 && !p.threads.other.at(2).queue_wait &&
            p.threads.other.at(2).gpr[3]==canceled,"forced destroy did not cancel its waiter");
    require(p.event_queues.syscall(p,130)==denied,"destroyed queue remained discoverable");
}

void write_guest() {
    constexpr unsigned entry=256,fail=0x500,proc=0x580,imports=0x640;
    constexpr unsigned queue=0x900,key=0x908,port=0x910,param=0x920,config=0x940,event=0x980;
    constexpr std::array nids={0x0b168f92u,0xcd7bc431u,create,attach,0x89be28f2u,
                               0x74a66af0u,detach,0xca5ac370u};
    constexpr unsigned module_stub=0x800,audio_stubs=0x810;
    nova::Ppu image(4096);
    image.store(0,0x7f454c46);image.store(4,0x02020100);
    image.store(16,0x00020015);image.store(20,1);image.store(28,entry);
    image.store(36,64);image.store(52,0x00400038);image.store(56,0x00020000);
    image.store(64,1);image.store(68,7);
    image.store(100,image.memory.size());image.store(108,image.memory.size());
    image.store(120,0x60000002);image.store(140,proc);image.store(164,32);
    image.store(proc,32);image.store(proc+4,0x1b434cec);
    image.store(proc+24,imports);image.store(proc+28,imports+88);

    auto library=[&](unsigned off,unsigned name,std::string_view module,unsigned nidtable,
                     unsigned stubtable,unsigned stub,std::span<const unsigned> ids) {
        image.store(off,0x2c000001);image.store(off+4,ids.size());
        image.store(off+16,name);image.store(off+20,nidtable);image.store(off+24,stubtable);
        std::memcpy(image.memory.data()+name,module.data(),module.size());
        for(unsigned i=0;i<ids.size();++i) {
            image.store(nidtable+4*i,ids[i]);image.store(stubtable+4*i,stub+4*i);
            image.store(stub+4*i,0x4e800020);
        }
    };
    constexpr std::array sysmodule={0x32267a31u};
    library(imports,0x6a0,"cellSysmodule",0x700,0x740,module_stub,sysmodule);
    library(imports+44,0x6b0,"cellAudio",0x704,0x744,audio_stubs,nids);
    image.store(param+4,2);image.store(param+12,8);

    auto pc=entry;
    auto emit=[&](uint32_t word) {image.store(pc,word);pc+=4;};
    auto li=[&](unsigned r,unsigned v) {emit(0x38000000|(r<<21)|v);};
    auto lwz=[&](unsigned r,unsigned addr) {emit(0x80000000|(r<<21)|addr);};
    auto ld=[&](unsigned r,unsigned addr) {emit(0xe8000000|(r<<21)|addr);};
    auto bl=[&](unsigned to) {emit(0x48000001|((to-pc)&0x03fffffc));};
    auto hle=[&](unsigned i) {bl(audio_stubs+4*i);};
    auto sc=[&](unsigned nr) {li(11,nr);emit(0x44000002);};
    auto bne=[&]() {emit(0x40820000|((fail-pc)&0xfffc));};
    auto equal=[&](unsigned r,unsigned v) {emit(0x2c000000|(r<<16)|v);bne();};
    auto status=[&](uint32_t expected) {
        if(expected>>16) emit(0x6c630000|(expected>>16)); // xoris r3,r3,high
        equal(3,expected&65535);
    };
    auto receive=[&](unsigned usec) {
        lwz(3,queue);li(4,event);
        if(usec<=32767) li(5,usec);
        else {
            emit(0x3ca00000|(usec>>16)); // lis r5,high
            emit(0x60a50000|(usec&65535)); // ori r5,r5,low
        }
        sc(130);
    };

    li(3,0x11);bl(module_stub);status(0);
    hle(0);status(0);
    li(3,param);li(4,port);hle(1);status(0);
    li(3,queue);li(4,key);hle(2);status(0);
    ld(3,key);hle(3);status(0);
    receive(1000);status(timed_out); // A queue alone does not produce events.
    lwz(3,port);hle(4);status(0);
    receive(250000);status(0); // The sole PPU thread waits for a real mixer deadline.
    for(unsigned g=4;g<=7;++g) emit(0xf8000000|(g<<21)|(event+8*(g-4)));
    lwz(6,event+4);lwz(7,queue);emit(0x7c063800);bne(); // cmpw r6,r7
    lwz(6,event+8);equal(6,0);

    // The guest can refill the ring using the audio config and updated read index.
    lwz(3,port);li(4,config);hle(5);status(0);
    lwz(6,config);emit(0x80e60004); // lwz r7,4(r6) -- current read index
    emit(0x1ce70800);               // mulli r7,r7,2048 -- stereo block bytes
    lwz(6,config+28);emit(0x7cc63a14); // add r6,r6,r7
    emit(0x3ce03f80);emit(0x90e60000); // lis r7,0x3f80; stw r7,0(r6)
    ld(3,key);hle(6);status(0);
    lwz(3,queue);sc(133);status(0);
    receive(12000);status(timed_out); // Started port now has no subscriber.
    lwz(3,queue);li(4,0);sc(129);status(0);
    receive(1000);status(denied);
    hle(7);status(0);
    li(3,42);sc(3);
    require(pc<fail,"audio ELF overlaps failure handler");
    pc=fail;li(3,9);sc(3);
    std::ofstream file("audio-notify-fixture.elf",std::ios::binary);
    file.write(reinterpret_cast<const char*>(image.memory.data()),image.memory.size());
    require(bool(file),"could not write open audio ELF");
}
}

int main(int argc,char** argv) try {
    if(argc==2 && std::string_view(argv[1])=="--fixture") write_guest();
    else queue_test();
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
