#pragma once
#include <span>
#include <stdexcept>
#include <vector>
#include <cstdint>
#include <algorithm>

namespace nova {
struct Self {
    using U=std::uint64_t;
    struct Segment { U source, dest, size; };
    std::span<const std::uint8_t> bytes;
    U elf, ph, count, table;
    unsigned encrypted{}, compressed{};
    std::vector<Segment> loads;

    void check(U pos,U size) const {
        if(pos>bytes.size() || size>bytes.size()-pos)
            throw std::runtime_error("SELF range outside file");
    }
    U get(U pos, unsigned n=8) const {
        check(pos,n);
        U v=0;
        while(n--) v=(v<<8)|bytes[pos++];
        return v;
    }
    explicit Self(std::span<const std::uint8_t> image):bytes(image) {
        if(get(0)!=0x5343450000000002ULL || get(10,2)!=1)
            throw std::runtime_error("expected SCE SELF v2");
        const U header=get(16);
        check(0,header);
        elf=get(48); ph=get(56); table=get(72);
        check(elf,64);
        if(get(elf,7)!=0x7f454c46020201ULL || get(elf+18,2)!=21 || get(elf+54,2)!=56)
            throw std::runtime_error("bad SELF PPC64 header");
        count=get(elf+56,2);
        if(!count || count>128 || elf+64>header || ph>header || table>header ||
           count*56>header-ph || count*32>header-table)
            throw std::runtime_error("invalid SELF tables");
        for(U i=0;i<count;i++) {
            U p=ph+56*i, s=table+32*i;
            if(get(p,4)!=1) continue;
            const U src=get(s), len=get(s+8), dest=get(p+8), filesz=get(p+32);
            check(src,len);
            if(filesz>get(p+40) || (len && src<header))
                throw std::runtime_error("invalid SELF segment");
            if(len && get(s+28,4)) ++encrypted;
            if(len && get(s+16,4)!=1) ++compressed;
            if(!encrypted && !compressed && len<filesz) throw std::runtime_error("short segment");
            loads.push_back({src,dest,filesz});
        }
        if(loads.empty()) throw std::runtime_error("no SELF load segments");
    }
    std::vector<std::uint8_t> unpack() const {
        if(encrypted) throw std::runtime_error("encrypted SELF payload unavailable");
        if(compressed) throw std::runtime_error("compressed SELF unsupported");
        const U limit=64*1024*1024, off=get(elf+32);
        if(off<64 || off>limit-count*56) throw std::runtime_error("bad ELF table offset");
        U size=off+count*56;
        for(auto seg:loads) {
            if(seg.dest>limit || seg.size>limit-seg.dest) throw std::runtime_error("SELF image too large");
            size=std::max(size,seg.dest+seg.size);
        }
        std::vector<std::uint8_t> out(size);
        for(auto seg:loads) std::copy_n(bytes.data()+seg.source,seg.size,out.data()+seg.dest);
        std::copy_n(bytes.data()+elf,64,out.data());
        std::copy_n(bytes.data()+ph,count*56,out.data()+off);
        return out;
    }
};
}
