#include "loader/self/SELFMetadata.hpp"
#include "loader/GameLoader.hpp"
#include "filesystem/SysCacheArchive.hpp"
#include "filesystem/VFSFileTable.hpp"
#include "loader/sfo/SFOMetadata.hpp"
#include "loader/elf/ELFLoader.hpp"
#include "loader/self/SELFHeader.hpp"
#include "filesystem/devices/DevBDVD.hpp"
#include "core/Emulator.hpp"
#include "core/runtime/RuntimeBudget.hpp"
#include <fstream>
#include <ostream>

namespace nova {
static std::vector<std::uint8_t> read_file(const std::filesystem::path& path,size_t limit) {
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    auto n=in.tellg();
    if(n<4 || size_t(n)>limit) throw std::runtime_error("missing or oversized input");
    std::vector<std::uint8_t> bytes(n);
    if(!in.seekg(0).read(reinterpret_cast<char*>(bytes.data()),n))
        throw std::runtime_error("short read");
    return bytes;
}

int boot(const std::filesystem::path& path,bool disc,BootAction action,std::ostream& log,PadSampler input,
         const std::filesystem::path& cache_file) {
    const bool inspect=action==BootAction::Inspect;
    auto executable=path;
    SFOMetadata info;
    if(disc) {
        Bdvd mount(path);
        info=parse_sfo(read_file(mount.resolve("/dev_bdvd/PS3_GAME/PARAM.SFO"),1<<20));
        log<<info.id<<" | "<<info.title<<" | "<<info.version<<'\n';
        executable=mount.resolve("/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN");
    }
    auto bytes=read_file(executable,64<<20);
    if(bytes.front()=='S') {
        Self self(bytes);
        log<<"SELF: ph="<<self.count<<" load="<<self.loads.size()
           <<" encrypted="<<self.encrypted<<" compressed="<<self.compressed<<'\n';
        if(inspect) return 0;
        if(self.encrypted) {
#ifdef _WIN32
            if(self.get(8,2)!=1 || !std::filesystem::is_regular_file("app-315.local")) return 4;
            auto profile=read_file("app-315.local",48);
            bytes=decode_app(self,profile);
            log<<"Verified SELF segments: "<<self.encrypted<<std::endl;
#else
            return 4;
#endif
        } else bytes=self.unpack();
    }
    HybridModuleManager modules;
    auto cpu=load_elf(bytes,&modules);
    if(action==BootAction::CheckImports)
        return modules.check_imports(cpu,log)?0:3;
    if(disc) cpu.sysutil.disc=std::make_shared<Bdvd>(path);
    cpu.sysutil.metadata=std::move(info);
    if(inspect) { log<<"ELF entry "<<cpu.pc<<'\n'; return 0; }
    if(input) set_pad_sampler(cpu,std::move(input));
    std::shared_ptr<SysCacheArchive> cache;
    if(!cache_file.empty()) {
        cache=std::make_shared<SysCacheArchive>(cache_file);
        cpu.sysutil.files=std::make_shared<DiscFileTable>();
        cache->load(*cpu.sysutil.files);
        cpu.sysutil.files->checkpoint_cache=[cache](DiscFileTable& table) {cache->checkpoint(table);};
    }
    log<<"PPU entry 0x"<<std::hex<<cpu.pc<<" TOC 0x"<<cpu.gpr[2]<<std::dec<<std::endl;
    unsigned result;
    try { result=execute(cpu,disc?disc_budget():1000000u,&modules); }
    catch(...) {
        log<<"Stopped at PC=0x"<<std::hex<<cpu.pc;
        if(!(cpu.pc&3) && cpu.pages.allows(cpu.pc,4,MemoryManager::Execute))
            log<<" op=0x"<<cpu.fetch(cpu.pc);
        log<<" lr=0x"<<cpu.lr<<" r3=0x"<<cpu.gpr[3]<<" r4=0x"<<cpu.gpr[4]
           <<" r5=0x"<<cpu.gpr[5]<<" r6=0x"<<cpu.gpr[6]
           <<" r7=0x"<<cpu.gpr[7]<<" r8=0x"<<cpu.gpr[8]<<" r9=0x"<<cpu.gpr[9]
           <<" r10=0x"<<cpu.gpr[10]<<" r11=0x"<<cpu.gpr[11]<<std::dec<<std::endl;
        throw;
    }
    if(cache) cache->save(*cpu.sysutil.files);
    log<<"PPU exit: "<<result<<'\n';
    return 0;
}
}
