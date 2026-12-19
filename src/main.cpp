#include "ppu.hpp"
#include "elf.hpp"
#include "self.hpp"
#include "io/bdvd.hpp"
#include <string_view>
#include <iostream>

int main(int argc, char** argv) {
    if(argc==3 && (std::string_view(argv[1])=="--elf" || std::string_view(argv[1])=="--boot")) {
        try {
            auto path=std::string_view(argv[1])=="--boot"
                ? nova::Bdvd(argv[2]).resolve("/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN")
                : std::filesystem::path(argv[2]);
            std::ifstream f(path,std::ios::binary|std::ios::ate);
            auto length=f.tellg();
            if(length<64 || length>64*1024*1024) throw std::runtime_error("invalid ELF file size");
            std::vector<std::uint8_t> bytes(length);
            if(!f.seekg(0).read(reinterpret_cast<char*>(bytes.data()),length))
                throw std::runtime_error("cannot read ELF");
            if(bytes[0]=='S') {
                nova::Self self(bytes);
                std::cout<<"SELF: ph="<<self.count<<" load="<<self.loads.size()
                         <<" encrypted="<<self.encrypted<<" compressed="<<self.compressed<<std::endl;
                if(self.encrypted) return 4;
                bytes=self.unpack();
            }
            auto cpu=nova::load_elf(bytes);
            auto result=nova::execute(cpu,1000000);
            std::cout<<"PPU exit: "<<result<<"\n";
            return 0;
        } catch(const std::exception& e) {
            std::cerr<<e.what()<<'\n';
            return 1;
        }
    }
    if(argc==3 && std::string_view(argv[1])=="--disc") {
        try {
            nova::Bdvd disc(argv[2]);
            nova::Ppu p(4096);
            disc.read("/dev_bdvd/PS3_GAME/PARAM.SFO",0,std::span(p.memory).first(20));
            disc.read("/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN",0,std::span(p.memory).subspan(32,16));
            if(p.load(0)!=0x00505346) throw std::runtime_error("bad SFO");
            if(p.load(32)==0x53434500) std::cout<<"SELF container, boot unsupported\n";
            else if(p.load(32)==0x7f454c46) std::cout<<"ELF container\n";
            else throw std::runtime_error("unknown executable");
            return 0;
        } catch(const std::exception& e) {
            std::cerr<<e.what()<<'\n';
            return 1;
        }
    }
    if(argc!=1) return 2;
    nova::Ppu cpu(256);
    // li r3,40 | addi r3,r3,2 | stw r3,128(0) | lwz r4,128(0)
    constexpr unsigned program[] = {0x38600028, 0x38630002, 0x90600080, 0x80800080};
    unsigned address = 0;
    for (auto op : program) {
        cpu.store(address, op);
        address += 4;
    }
    for (unsigned i = 0; i < 4; ++i) cpu.step();
    std::cout << "NOVA PS3 | PPU demo | r4 = " << cpu.gpr[4] << '\n';
    return cpu.gpr[4] == 42 ? 0 : 1;
}
