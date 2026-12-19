#include "jit/JITManager.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
#define NOVA_WIN64_JIT
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace nova {
struct Block {
    uint64_t pc=~0ULL;
    std::vector<uint32_t> words;
    void* entry=nullptr;
    unsigned hits=0;
    bool loop=false;
    void reset() {
#ifdef NOVA_WIN64_JIT
        if(entry) VirtualFree(entry,0,MEM_RELEASE);
#endif
        entry=nullptr;
        words.clear();
        loop=false;
        hits=0;
    }
    ~Block(){ reset(); }
};

struct JITManager::Cache {
    std::array<Block,128> slots;
    unsigned count=0;
};
JITManager::JITManager():cache(std::make_unique<Cache>()) {}
JITManager::~JITManager()=default;
unsigned JITManager::compiled() const { return cache->count; }

#ifdef NOVA_WIN64_JIT
// Windows x64 ABI: RCX points at exactly 32 guest GPRs, EDX holds the trip count.
// Only register offsets, integer literals and an internal loop edge are emitted.
static bool compile(Block& block,const Ppu& cpu) {
    std::vector<unsigned char> code;
    auto imm=[&](uint32_t value) {
        for(int j=0;j<4;j++) code.push_back(value>>(8*j));
    };
    auto mem=[&](unsigned opcode,unsigned reg) {
        code.push_back(0x48);
        code.push_back(opcode);
        code.push_back(0x81);
        imm(8*reg);
    };
    for(unsigned i=0;i<32;i++) {
        auto pc=cpu.pc+4*i;
        if(!cpu.pages.allows(pc,4,MemoryManager::Execute)) break;
        auto w=cpu.fetch(pc);
        unsigned op=w>>26,t=(w>>21)&31,a=(w>>16)&31;
        if(i && w==(0x42000000u|((-4u*i)&0xffff))) {
            block.loop=true;
            block.words.push_back(w);
            code.insert(code.end(),{0xff,0xca,0x0f,0x85}); // dec edx / jnz start
            imm(0u-static_cast<uint32_t>(code.size()+4));
            break;
        }
        if(op==14 || op==15) {
            uint32_t value=uint32_t(int16_t(w))<<(op==15?16:0);
            if(a) mem(0x8b,a);
            else code.insert(code.end(),{0x31,0xc0});
            code.insert(code.end(),{0x48,0x05});
            imm(value);
            mem(0x89,t);
        } else if(op==24) {
            mem(0x8b,t);
            code.insert(code.end(),{0x48,0x0d});
            imm(w&0xffff);
            mem(0x89,a);
        } else break;
        block.words.push_back(w);
    }
    if(code.empty()) return false;
    code.push_back(0xc3);
    auto size=code.size();
    void* p=VirtualAlloc(nullptr,size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!p) return false;
    std::memcpy(p,code.data(),size);
    DWORD old;
    if(!VirtualProtect(p,size,PAGE_EXECUTE_READ,&old) ||
       !FlushInstructionCache(GetCurrentProcess(),p,size)) {
        VirtualFree(p,0,MEM_RELEASE);
        return false;
    }
    block.entry=p;
    return true;
}
#endif

unsigned JITManager::run(Ppu& cpu,unsigned remaining) {
#ifdef NOVA_WIN64_JIT
    if(!remaining || (cpu.pc&3)) return 0;
    auto& block=cache->slots[(cpu.pc>>2)%cache->slots.size()];
    if(block.pc!=cpu.pc) {
        block.reset();
        block.pc=cpu.pc;
    }
    if(!block.entry) {
        if(block.hits>=8 || ++block.hits<8) return 0;
        if(!compile(block,cpu)) return 0;
        ++cache->count;
    }
    const unsigned length=static_cast<unsigned>(block.words.size());
    if(remaining<length) return 0;
    for(unsigned i=0;i<length;i++) {
        auto pc=cpu.pc+4*i;
        if(!cpu.pages.allows(pc,4,MemoryManager::Execute) || cpu.fetch(pc)!=block.words[i]) {
            block.reset();
            return 0;
        }
    }
    unsigned trips=1;
    if(block.loop) {
        trips=remaining/length;
        if(cpu.ctr && cpu.ctr<trips) trips=static_cast<unsigned>(cpu.ctr);
    }
    using Fn=void(*)(uint64_t*,unsigned);
    reinterpret_cast<Fn>(block.entry)(cpu.gpr.data(),trips);
    if(!block.loop || !(cpu.ctr-=trips)) cpu.pc+=4*length;
    return length*trips;
#else
    return 0;
#endif
}
}
