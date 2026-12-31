#include "loader/elf/ELFLoader.hpp"
#include "loader/elf/PSL1GHTImports.hpp"
#include "cpu/ppu/PPUTls.hpp"

namespace nova {
Ppu load_elf(std::span<const std::uint8_t> image, HybridModuleManager* modules) {
    using U=std::uint64_t;
    auto field=[&](U off,unsigned bytes) {
        if(off>image.size() || bytes>image.size()-off) throw std::runtime_error("truncated ELF");
        U result=0;
        for(unsigned i=0;i<bytes;++i) result=result*256+image[off+i];
        return result;
    };
    if(field(0,7)!=0x7f454c46020201ULL || field(16,2)!=2 || field(18,2)!=21 ||
       field(20,4)!=1 || field(52,2)!=64 || field(54,2)!=56)
        throw std::runtime_error("expected ELF64 BE PPC64 executable");
    const U start=field(24,8), table=field(32,8), count=field(56,2);
    if(start%4 || count>128 || table>image.size() || count*56>image.size()-table)
        throw std::runtime_error("invalid program table");
    const bool descriptor=field(7,1)==0x66;
    Ppu cpu((descriptor?256u:64u)*1024*1024);
    cpu.pages.clear();
    bool entry=false;
    std::vector<std::pair<U,U>> code;
    struct Segment { U addr,end,pos,length,rights; };
    std::vector<Segment> segments;
    constexpr U high=0x10000000, mapper=0x30000000, granule=65536;
    const bool sysv=field(7,1)==0;
    for(U i=0;i<count;i++) {
        const U h=table+56*i;
        if(field(h,4)==7) {
            cpu.tls.source=field(h+16,8);
            cpu.tls.initialized=field(h+32,8);
            cpu.tls.size=field(h+40,8);
            if(cpu.tls.initialized>cpu.tls.size) throw std::runtime_error("bad PT_TLS");
        }
        if(field(h,4)==2 || field(h,4)==3) throw std::runtime_error("dynamic ELF unsupported");
        if(field(h,4)!=1) continue;
        U pos=field(h+8,8), addr=field(h+16,8), length=field(h+32,8), size=field(h+40,8);
        if(length>size || pos>image.size() || length>image.size()-pos)
            throw std::runtime_error("invalid PT_LOAD segment");
        if(!size) continue; // no range to map or charge
        const U limit=sysv && addr>=high?mapper:cpu.memory.size();
        if(addr>=limit || size>limit-addr) throw std::runtime_error("invalid PT_LOAD segment");
        segments.push_back({addr,addr+size,pos,length,field(h+4,4)&7});
    }
    std::ranges::sort(segments,{},&Segment::addr);
    U previous_end=0;
    for(const auto& s:segments) {
        if(s.addr<previous_end) throw std::runtime_error("overlapping segments");
        previous_end=s.end;
        if(s.addr<high) cpu.pages.map(s.addr,s.end-s.addr,s.rights);
    }
    U window=0,window_end=0,physical=0;
    for(size_t i=0;i<segments.size();++i) {
        const auto& s=segments[i];
        U dest=s.addr;
        if(s.addr>=high) {
            if(s.addr>=window_end) {
                // Adjacent or shared granules occupy one contiguous backing
                // allocation. Padding and holes never acquire guest rights.
                window=s.addr & ~(granule-1);
                window_end=(s.end+granule-1) & ~(granule-1);
                for(size_t j=i+1;j<segments.size() && (segments[j].addr & ~(granule-1))<=window_end;++j)
                    window_end=(segments[j].end+granule-1) & ~(granule-1);
                physical=cpu.pages.allocate(window_end-window,granule,MemoryManager::Owner::ElfImage);
                if(!physical) throw std::runtime_error("insufficient RAM for ELF image");
            }
            dest=physical+s.addr-window;
            cpu.image_ranges.emplace(uint32_t(s.addr),Ppu::ImageRange{uint32_t(s.end),uint32_t(dest),uint32_t(s.rights)});
        }
        std::copy_n(image.data()+s.pos,s.length,cpu.memory.data()+dest);
        if(s.rights&1) code.emplace_back(s.addr,s.addr+s.length);
        if(start>=s.addr && start-s.addr<=s.length && (descriptor?8u:4u)<=s.length-(start-s.addr)) entry=true;
    }
    if(!entry) throw std::runtime_error("entry outside loaded segments");
    auto file_segment=[&](U addr,U bytes) -> const Segment* {
        for(const auto& s:segments)
            if(addr>=s.addr && addr-s.addr<=s.length && bytes<=s.length-(addr-s.addr)) return &s;
        return nullptr;
    };
    U pc=start,stack_bytes=1024*1024;
    bool psl1ght=false;
    // PSL1GHT crt0.S and lv2.ld: _start lives in .rodata, distinct from
    // both ._start (instructions) and __start (.opd). Never infer this ABI
    // solely because e_entry happens to point into non-executable memory.
    if(auto record=file_segment(start,24); sysv && field(48,4)==0 && record && record->rights==4) {
        bool process_param=false;
        for(U i=0;i<count;++i) {
            U h=table+56*i;
            if(field(h,4)!=0x60000001) continue;
            U va=field(h+16,8);
            const auto* backing=file_segment(va,32);
            if(process_param || !backing || !(backing->rights&4) || field(h+32,8)!=32 ||
               field(h+40,8)!=32 || field(h+8,8)!=backing->pos+(va-backing->addr) ||
               cpu.load(va)!=32 || cpu.load(va+4)!=0x13bcc5f6 || cpu.load(va+8)!=0x9000)
                throw std::runtime_error("invalid PSL1GHT process parameters");
            stack_bytes=cpu.load(va+20);
            process_param=true;
        }
        if(process_param) {
            pc=cpu.load(start);
            if(pc!=cpu.load(start+4) || cpu.load(start+8) || cpu.load(start+12) ||
               cpu.load(start+16) || cpu.load(start+20))
                throw std::runtime_error("invalid PSL1GHT crt entry record");
            if(stack_bytes<32768 || stack_bytes>cpu.memory.size() || stack_bytes%16)
                throw std::runtime_error("unsupported primary stack size");
            psl1ght=true;
        }
    }
    if(psl1ght) {
        extern void discover_psl1ght_opd(Ppu&,std::span<const uint8_t>);
        discover_psl1ght_opd(cpu,image);
        bool seen_tls=false;
        for(U i=0;i<count;++i) {
            const U h=table+56*i;
            if(field(h,4)!=7) continue;
            const U pos=field(h+8,8),va=cpu.tls.source,len=cpu.tls.initialized,mem=cpu.tls.size;
            const U align=std::max<U>(1,field(h+48,8));
            if(seen_tls || field(h+4,4)!=4 || !std::has_single_bit(align) || align>1048576 || mem>cpu.memory.size() ||
               va>=mapper || mem>mapper-va || pos>image.size() || len>image.size()-pos)
                throw std::runtime_error("invalid PSL1GHT PT_TLS layout");
            // Supported static templates start naturally aligned. Reject
            // nonzero first-byte offsets rather than misalign local-exec data.
            if(va%align || (len && pos%align)) throw std::runtime_error("unsupported PT_TLS alignment");
            if(len) {
                const auto* src=file_segment(va,len);
                if(!src || !(src->rights&4) || pos!=src->pos+(va-src->addr))
                    throw std::runtime_error("PT_TLS initializer outside file-backed readable segment");
            }
            cpu.tls.alignment=align;
            seen_tls=true;
        }
    }
    if(descriptor) {
        pc=cpu.load(start);
        cpu.gpr[2]=cpu.load(start+4);
    }
    if(descriptor || psl1ght) {
        const U alignment=descriptor?1024*1024:granule;
        auto stack=cpu.pages.allocate((stack_bytes+alignment-1)&~(alignment-1),alignment);
        if(!stack) throw std::runtime_error("no PPU stack space");
        cpu.stack=stack;
        cpu.stack_size=stack_bytes;
        cpu.gpr[1]=stack+stack_bytes-0x100;
        constexpr char executable[]="/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN";
        auto argv=cpu.gpr[1]+64;
        cpu.store(argv+4,argv+32);
        constexpr char homebrew[]="/app_home/guest.elf";
        if(psl1ght) std::copy_n(homebrew,sizeof(homebrew),cpu.memory.data()+argv+32);
        else std::copy_n(executable,sizeof(executable),cpu.memory.data()+argv+32);
        cpu.gpr[3]=1;
        cpu.gpr[4]=argv;
        cpu.gpr[5]=argv+16;
        cpu.gpr[7]=1;
        cpu.gpr[8]=cpu.tls.source;
        cpu.gpr[9]=cpu.tls.initialized;
        cpu.gpr[10]=cpu.tls.size;
        if(psl1ght && cpu.tls.size) setup_static_tls(cpu);
    }
    if(pc%4 || std::none_of(code.begin(),code.end(),[&](auto range) {
        return pc>=range.first && pc<range.second && range.second-pc>=4;
    })) throw std::runtime_error("entry outside executable segment");
    if(modules) {
        HybridModuleManager staged;
        for(U i=0;i<count;++i) {
            U h=table+i*56;
            if(field(h,4)!=0x60000002) continue;
            U addr=field(h+16,8);
            if(addr>UINT32_MAX || field(h+40,8)<32) throw std::runtime_error("PRX parameter range");
            if(psl1ght) staged.read_parameters(cpu,addr,psl1ght_import_counts(image,cpu,uint32_t(addr)));
            else staged.read_parameters(cpu,addr);
        }
        // Public PSL1GHT programs can import the resident GCM initializer
        // directly. Availability is distinct from creating its RSX context.
        // All normal argument/IO/quota checks and explicit unload still apply.
        if(psl1ght && staged.has_host_import(cpu,"cellGcmSys",0x15bae46b))
            cpu.sysutil.gcm.loaded=true;
        *modules=std::move(staged);
    }
    cpu.pc=pc;
    return cpu;
}

}
