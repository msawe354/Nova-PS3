#include "loader/GameLoader.hpp"
#include "loader/sfo/SFOMetadata.hpp"
#include "loader/elf/ELFLoader.hpp"
#include "loader/self/SELFHeader.hpp"
#include "filesystem/devices/DevBDVD.hpp"
#include "core/Emulator.hpp"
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

int boot(const std::filesystem::path& path,bool disc,bool inspect,std::ostream& log) {
    auto executable=path;
    if(disc) {
        Bdvd mount(path);
        auto info=parse_sfo(read_file(mount.resolve("/dev_bdvd/PS3_GAME/PARAM.SFO"),1<<20));
        log<<info.id<<" | "<<info.title<<" | "<<info.version<<'\n';
        executable=mount.resolve("/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN");
    }
    auto bytes=read_file(executable,64<<20);
    if(bytes.front()=='S') {
        Self self(bytes);
        log<<"SELF: ph="<<self.count<<" load="<<self.loads.size()
           <<" encrypted="<<self.encrypted<<" compressed="<<self.compressed<<'\n';
        if(inspect) return 0;
        if(self.encrypted) return 4;
        bytes=self.unpack();
    }
    HybridModuleManager modules;
    auto cpu=load_elf(bytes,&modules);
    if(inspect) { log<<"ELF entry "<<cpu.pc<<'\n'; return 0; }
    auto result=execute(cpu,1000000,&modules);
    log<<"PPU exit: "<<result<<'\n';
    return 0;
}
}
