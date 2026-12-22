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
#elif defined(__linux__) && defined(__x86_64__)
#define NOVA_SYSV64_JIT
#include <sys/mman.h>
#endif
#if defined(NOVA_WIN64_JIT) || defined(NOVA_SYSV64_JIT)
#define NOVA_NATIVE_JIT
#endif

namespace nova {
struct Block {
    uint64_t pc=~0ULL;
    std::vector<uint32_t> words;
    void* entry=nullptr;
    std::size_t bytes=0;
    unsigned hits=0;
    bool loop=false;
    void reset() {
#ifdef NOVA_WIN64_JIT
        if(entry) VirtualFree(entry,0,MEM_RELEASE);
#elif defined(NOVA_SYSV64_JIT)
        if(entry) munmap(entry,bytes);
#endif
        entry=nullptr;
        bytes=0;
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
bool JITManager::supported() {
#ifdef NOVA_NATIVE_JIT
    return true;
#else
    return false;
#endif
}

#ifdef NOVA_NATIVE_JIT
// Guest GPR pointer and trip count: RCX/EDX on Win64, RDI/ESI on SysV.
// Only bounded GPR offsets, integer literals and one internal edge are emitted.
static bool compile(Block& block,const Ppu& cpu,unsigned window) {
#ifdef NOVA_WIN64_JIT
    constexpr uint8_t gpr=0x81,trip=0xca;
#else
    constexpr uint8_t gpr=0x87,trip=0xce;
#endif
    std::vector<unsigned char> code{0xf3,0x0f,0x1e,0xfa}; // ENDBR64
    const auto start=static_cast<uint32_t>(code.size());
    auto imm=[&](uint32_t value) {
        for(int j=0;j<4;j++) code.push_back(value>>(8*j));
    };
    auto mem=[&](unsigned opcode,unsigned reg) {
        code.push_back(0x48);
        code.push_back(opcode);
        code.push_back(gpr);
        imm(8*reg);
    };
    for(unsigned i=0;i<std::min(window,32u);i++) {
        auto pc=cpu.pc+4*i;
        if(!cpu.pages.allows(pc,4,MemoryManager::Execute)) break;
        auto w=cpu.fetch(pc);
        unsigned op=w>>26,t=(w>>21)&31,a=(w>>16)&31;
        if(i && w==(0x42000000u|((-4u*i)&0xffff))) {
            block.loop=true;
            block.words.push_back(w);
            code.insert(code.end(),{0xff,trip,0x0f,0x85}); // dec trip counter / jnz start
            imm(start-static_cast<uint32_t>(code.size()+4));
            break;
        }
        if(op==14 || op==15) {
            uint32_t value=uint32_t(int16_t(w))<<(op==15?16:0);
            if(a) mem(0x8b,a);
            else code.insert(code.end(),{0x31,0xc0});
            code.insert(code.end(),{0x48,0x05});
            imm(value);
            mem(0x89,t);
        } else if(op>=24 && op<=27) { // ori, oris, xori, xoris
            mem(0x8b,t);
            uint32_t mask=(w&0xffffu)<<((op&1)?16:0);
            if(mask&0x80000000u) {
                // REX.W logical imm32 sign-extends, unlike PPC. Loading r8d
                // zero-extends the mask and preserves the Win64 trip counter.
                code.insert(code.end(),{0x41,0xb8}); imm(mask); // mov r8d,imm32
                code.insert(code.end(),{0x4c,uint8_t(op<26?0x09:0x31),0xc0});
            } else {
                code.insert(code.end(),{0x48,uint8_t(op<26?0x0d:0x35)});
                imm(mask);
            }
            mem(0x89,a);
        } else if(op==30 && !(w&1)) {
            unsigned sh=((w>>11)&31)|((w&2)<<4), limit=((w>>6)&31)|(w&32);
            unsigned md=(w>>2)&7;
            bool left=md==1 && limit==63-sh; // rldicr: sldi
            bool right=md==0 && limit==((64-sh)&63); // rldicl: srdi
            if(!left && !right) break;
            mem(0x8b,t);
            unsigned count=left?sh:limit;
            if(count) code.insert(code.end(),{0x48,0xc1,uint8_t(left?0xe0:0xe8),uint8_t(count)});
            mem(0x89,a);
        } else break;
        block.words.push_back(w);
    }
    if(block.words.empty()) return false;
    code.push_back(0xc3);
    auto size=code.size();
#ifdef NOVA_WIN64_JIT
    void* p=VirtualAlloc(nullptr,size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!p) return false;
    std::memcpy(p,code.data(),size);
    DWORD old;
    if(!VirtualProtect(p,size,PAGE_EXECUTE_READ,&old) ||
       !FlushInstructionCache(GetCurrentProcess(),p,size)) {
        VirtualFree(p,0,MEM_RELEASE);
        return false;
    }
#else
    void* p=mmap(nullptr,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(p==MAP_FAILED) return false;
    std::memcpy(p,code.data(),size);
    if(mprotect(p,size,PROT_READ|PROT_EXEC)!=0) {
        munmap(p,size);
        return false;
    }
    auto chars=static_cast<char*>(p);
    __builtin___clear_cache(chars,chars+size);
#endif
    block.entry=p;
    block.bytes=size;
    return true;
}
#endif

unsigned JITManager::run(Ppu& cpu,unsigned remaining,unsigned window) {
#ifdef NOVA_NATIVE_JIT
    if(!remaining || !window || (cpu.pc&3)) return 0;
    auto& block=cache->slots[(cpu.pc>>2)%cache->slots.size()];
    if(block.pc!=cpu.pc || block.words.size()>window) {
        block.reset();
        block.pc=cpu.pc;
    }
    if(!block.entry) {
        if(block.hits>=8 || ++block.hits<8) return 0;
        if(!compile(block,cpu,window)) return 0;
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
