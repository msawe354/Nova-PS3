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
         const std::filesystem::path& cache_file,const std::filesystem::path& data_root) {
    const bool inspect=action==BootAction::Inspect;
    auto executable=path;
    SFOMetadata info;
    std::shared_ptr<Bdvd> mount;
    if(disc || !data_root.empty()) {
        mount=std::make_shared<Bdvd>(disc?path:data_root);
        info=parse_sfo(read_file(mount->resolve("/dev_bdvd/PS3_GAME/PARAM.SFO"),1<<20));
        log<<info.id<<" | "<<info.title<<" | "<<info.version<<'\n';
        if(disc) executable=mount->resolve("/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN");
    }
    if(!data_root.empty()) log<<"Using external executable with /dev_bdvd mounted.\n";
    auto bytes=read_file(executable,64<<20);
    const bool standalone=!mount && !bytes.empty() && bytes.front()==0x7f;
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
    cpu.sysutil.disc=std::move(mount);
    cpu.sysutil.metadata=std::move(info);
    if(inspect) { log<<"ELF entry "<<cpu.pc<<'\n'; return 0; }
    if(input) set_pad_sampler(cpu,std::move(input));
    std::optional<SysCacheArchive> cache;
    if(!cache_file.empty()) {
        cache.emplace(cache_file);
        cpu.sysutil.files=std::make_shared<DiscFileTable>();
        cache->load(*cpu.sysutil.files);
    }
    if(standalone) {
        // Private RAM volume, discarded on exit. Never resolve a guest HDD path
        // against the host or include these files in the system cache.
        if(!cpu.sysutil.files) cpu.sysutil.files=std::make_shared<DiscFileTable>();
        cpu.sysutil.files->directories.emplace("/dev_hdd0",DiscFileTable::Directory{0777,std::time(nullptr)});
    }
    log<<"PPU entry 0x"<<std::hex<<cpu.pc<<" TOC 0x"<<cpu.gpr[2]<<std::dec<<std::endl;
    unsigned result;
    try { result=execute(cpu,cpu.sysutil.disc ? disc_budget() : elf_budget(),&modules); }
    catch(...) {
        log<<"Stopped at PC=0x"<<std::hex<<cpu.pc;
        if(!(cpu.pc&3) && cpu.can_fetch(cpu.pc))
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
