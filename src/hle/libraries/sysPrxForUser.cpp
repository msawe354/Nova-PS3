#include "hle/HLEModule.hpp"
#include "kernel/synchronization/GuestSpinlock.hpp"
#include "cpu/ppu/PPUTls.hpp"
#include <algorithm>
#include <chrono>
namespace nova {
namespace {
void at_exit(Ppu& p) {
    auto descriptor=p.gpr[3];
    if(!descriptor || descriptor>UINT32_MAX || p.exit_handlers.size()>=256) {
        p.gpr[3]=UINT64_MAX;
        return;
    }
    p.translate(descriptor,8,MemoryManager::Read);
    p.fetch(p.load(descriptor));
    p.exit_handlers.push_back(uint32_t(descriptor));
    p.gpr[3]=0;
}
constexpr uint32_t free_owner=0xffffffff, dead=0xfffffffe;
void create(Ppu& c) {
    auto p=c.gpr[3],attr=c.gpr[4];
    c.translate(p,24,MemoryManager::Write);
    c.translate(attr,8,MemoryManager::Read);
    auto flags=c.load(attr)|c.load(attr+4);
    c.store(p,free_owner); c.store(p+4,0); c.store(p+8,flags);
    c.store(p+12,0); c.store(p+16,uint32_t(p)); c.store(p+20,0);
    c.gpr[3]=0;
}
template<int Action> void mutex_op(Ppu& c) {
    auto p=c.gpr[3];
    c.translate(p,24,MemoryManager::Write);
    uint32_t owner=c.load(p),depth=c.load(p+12);
    auto& result=c.gpr[3];
    // A zero-filled object has no LV2 wait queue. Thread ID zero is
    // never allocated, so queuing behind it would strand the caller.
    if(!owner || owner==dead || !c.load(p+16)) {
        if(std::getenv("NOVA_HLE_PROFILE")) {
            static thread_local unsigned count=0;
            if(count++<5) std::fprintf(stderr,"Scheduler invalid mutex op=%d thread=%u owner=%u queue=%u\n",
                Action,c.id,owner,c.load(p+16));
        }
        result=0x80010005;
        return;
    }
    if(Action==0) {
        if(owner!=free_owner) { result=0x8001000a; return; }
        c.store(p,dead);
    } else if(Action==1 || Action==3) {
        if(owner==free_owner) c.store(p,c.id);
        else if(owner!=c.id) {
            if constexpr(Action==3) {result=0x8001000a;return;}
            c.mutex=p;
            c.deadline=c.gpr[4]?thread_clock()+c.gpr[4]:0;
            c.threads.reschedule=true;
        }
        else if(c.load(p+8)&16) {
            if(depth==UINT32_MAX) {result=0x80010009;return;}
            c.store(p+12,depth+1);
        } else {result=Action==3?0x8001000a:0x80010008; return;}
    } else {
        if(owner!=c.id) {result=0x80010009; return;}
        if(depth) c.store(p+12,depth-1);
        else c.store(p,free_owner);
    }
    result=0;
}
void thread_id(Ppu& c) {
    auto p=c.gpr[3];
    c.translate(p,8,MemoryManager::Write);
    c.store(p,0); c.store(p+4,c.id); c.gpr[3]=0;
}
void time_us(Ppu& c) {
    using namespace std::chrono;
    c.gpr[3]=duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}
}
HostCall resolve_user(uint32_t nid) {
    extern HostCall plain_spu_elf_function(uint32_t);
    if(auto fn=plain_spu_elf_function(nid))return fn;
    extern HostCall mapper_function(uint32_t);
    extern HostCall condition_function(uint32_t);
    if(auto fn=condition_function(nid)) return fn;
    switch(nid) {
    case 0x8c2bb498: // Initialize and Unlock have void return types.
    case 0x5267cb35: return [](Ppu& p){guest_spinlock::clear(p,p.gpr[3]);};
    case 0x722a0254: return [](Ppu& p){
        const auto addr=p.gpr[3];
        if(!guest_spinlock::available(p,addr)){p.gpr[3]=0x8001000a;return;}
        guest_spinlock::claim(p,addr);p.gpr[3]=0;
    };
    case 0xa285139d: return [](Ppu& p){
        const auto addr=p.gpr[3];
        if(guest_spinlock::available(p,addr))guest_spinlock::claim(p,addr);
        else {p.spin_word=uint32_t(addr);p.threads.reschedule=true;}
    };
    case 0x4f7172c9: return [](Ppu& p) {
        auto addr=p.gpr[3];
        auto contains=[&](const ThreadState& t) {
            return !t.ended && addr>=t.stack && addr-t.stack<t.stack_size;
        };
        p.gpr[3]=contains(p) || std::ranges::any_of(p.threads.other,[&](const auto& pair) {
            return contains(pair.second);
        });
    };
    case 0x24a1ea07: return [](Ppu& p){p.threads.create(p);};
    case 0xe6f2c1e7: return [](Ppu& p){p.sysutil.process_exit=unsigned(p.gpr[3]);};
    case 0x13b1aada: return [](Ppu& p){p.threads.join(p);};
    case 0xaff080a4: return [](Ppu& p){p.threads.finish(p);};
    case 0x2c847572: case 0x96328741: return at_exit;
    case 0x68b9b011: return [](Ppu& p) {
        auto offset=p.translate(p.gpr[3],p.gpr[5],MemoryManager::Write);
        std::fill_n(p.memory.data()+offset,p.gpr[5],uint8_t(p.gpr[4]));
    };
    case 0x2f85c0ef: return create;
    case 0x1573dc3f: return mutex_op<1>;
    case 0xaeb78725: return mutex_op<3>;
    case 0x1bc200f4: return mutex_op<2>;
    case 0xc3476d0c: return mutex_op<0>;
    case 0x350d454e: return thread_id;
    case 0x8461e528: case 0xa6966469: return time_us;
    default: return mapper_function(nid);
    }
}
bool try_setup_static_tls(Ppu& cpu,ThreadState& thread) {
    auto& tls=thread.tls;
    if(!tls.thread_pointer) {
        if(tls.size>cpu.memory.size() || tls.initialized>tls.size ||
           !std::has_single_bit(tls.alignment) || tls.alignment>1048576)
            throw std::runtime_error("invalid static TLS layout");
        const auto source=tls.initialized?cpu.backing(tls.source,tls.initialized,MemoryManager::Read):0;
        const auto prefix=tls_block_offset(tls.alignment);
        const uint64_t granule=tls.alignment<=65536?65536:1048576;
        const uint64_t bytes=(std::max<uint64_t>(tls.size,ppu_tp_bias)+prefix+granule-1)&~(granule-1);
        const auto base=cpu.pages.allocate(bytes,granule);
        if(!base) return false;
        auto area=cpu.memory.data()+base;
        std::fill_n(area,bytes,0);
        if(tls.initialized) std::copy_n(cpu.memory.data()+source,tls.initialized,area+prefix);
        tls.thread_pointer=base+prefix+ppu_tp_bias;
    }
    thread.gpr[13]=tls.thread_pointer;
    return true;
}
void setup_static_tls(Ppu& cpu) {
    if(!try_setup_static_tls(cpu,cpu)) throw std::runtime_error("no memory for TLS");
}
void initialize_tls(Ppu& cpu) {
    setup_static_tls(cpu);
    cpu.gpr[3]=0;
}
}
