#include "hle/HLEModule.hpp"
#include "rsx/RSXContext.hpp"
#include <iostream>
using namespace nova;
using namespace nova::rsx;
namespace {
void check(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
}
int main() try {
    Ppu p(4u<<20);
    auto call=[&](uint32_t nid,uint32_t a=0,uint32_t b=0) {
        auto fn=resolve_hle("cellGcmSys",nid);
        check(bool(fn),"unresolved polled flip import");p.gpr[3]=a;p.gpr[4]=b;fn(p);return p.gpr[3];
    };
    constexpr unsigned reset=0xb2e761d4,status=0x72a577ce,submit=0xdc09357e,wait=0x983fb9aa;
    const unsigned io=1u<<20,desc=256;
    auto& c=*(p.sysutil.gcm.context=std::make_shared<Context>());
    c.base=65536;c.buffers[0]={0,16,3,1};c.buffers[1]={16,16,3,1};
    p.sysutil.gcm.regions.push_back({io,0,io});
    p.vm.objects.emplace(0,VirtualAddressSpace::Object{3u<<20,64,65536,Context::local});
    p.vm.mappings.emplace(Context::local,0);
    p.store(desc,io);p.store(desc+4,io+1024);p.store(desc+8,io);
    std::vector<unsigned> pixels;
    p.sysutil.present_frame=[&](const auto& bytes,unsigned w,unsigned h){
        check(w==3&&h==1&&bytes.size()==12,"scanout geometry");pixels.push_back(bytes[2]);
    };
    p.store(Context::local,0x00000a00);p.store(Context::local+16,0x0000e100);
    for(unsigned i=0;i<2;i++) {
        const auto t=i*16667,base=p.load(desc+8);
        call(reset);check(call(status)!=0 && call(status)!=0,"reset should await a real flip");
        check(call(submit,desc,8)!=0 && p.load(desc+8)==base,"invalid buffer changed the FIFO");
        check(call(submit,desc,i)==0 && p.load(desc+8)==base+8,"queueing failed");
        call(wait,desc);
        check(p.load(desc+8)==base+20 && p.load(base+8)==0x80064 &&
              p.load(base+12)==16 && p.load(base+16)==0,"wait is not an offset/acquire packet");
        p.store(c.labels()+16,9); // display must release the reserved label
        p.store(c.control(),base+20-io);
        service_display(p,100+t);
        check(c.pending==i && p.load(c.control()+4)==base+8-io && call(status)!=0,"reported early");
        service_display(p,100+t+16666);
        check(call(status)!=0 && pixels.size()==i && p.load(c.labels()+16)==9,"early vblank");
        service_display(p,100+t+16667);
        check(!call(status)&&!call(status)&&c.front==i&&pixels.size()==i+1&&p.load(c.labels()+16)==0,
              "completed scanout did not release the flip");
        service_display(p,100+t+16667);check(p.load(c.control()+4)==base+20-io,"GPU wait not consumed");
    }
    check(pixels==std::vector<unsigned>({10,225}),"wrong scanout order");
    // A compound semaphore wait is a real FIFO barrier, not a no-op.
    const auto start=p.load(desc+8);
    constexpr auto offset=64u;
    p.store(start,0x80064);p.store(start+4,offset);p.store(start+8,7);
    p.store(start+12,0x40050);p.store(start+16,55);
    p.store(c.control(),start+20-io);service_display(p,35000);
    check(p.load(c.control()+4)==start-io && p.load(c.control()+8)!=55,"unreleased acquire advanced");
    p.store(c.labels()+offset,7);service_display(p,35001);
    check(p.load(c.control()+4)==start+20-io && p.load(c.control()+8)==55,"released acquire did not resume");
    const auto cursor=p.load(desc+8);p.store(desc+4,cursor+8);bool rejected=false;
    try {call(wait,desc);}catch(const std::exception&){rejected=true;}
    check(rejected && p.load(desc+8)==cursor,"unsupported refill silently emitted a partial wait");
    p.store(desc+4,cursor+16);
    const auto ticket=p.reservations.reserve(cursor,p.memory);
    const auto packet_word=p.load(cursor);
    p.pages.protect(0,4096,MemoryManager::Read);
    check(call(submit,desc,0)!=0 && p.load(desc+8)==cursor && p.load(cursor)==packet_word,
          "read-only descriptor accepted or partial packet emitted");
    check(ReservationTable::matches(ticket,cursor,p.memory),"rejected append invalidated the FIFO reservation");
    check(call(submit,0x30000000u,0)!=0,"unmapped descriptor accepted");
    p.pages.protect(0,4096,MemoryManager::Read|MemoryManager::Write);
    check(!call(submit,desc,0) && !ReservationTable::matches(ticket,cursor,p.memory),
          "valid append did not invalidate the FIFO reservation");
    std::cout<<"Flip polling, two VSYNC buffers and ordered GPU wait passed\n";
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
