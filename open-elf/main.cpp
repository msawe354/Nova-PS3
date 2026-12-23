#include "loader/elf/ELFLoader.hpp"
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <vector>

namespace fs=std::filesystem;
namespace {
constexpr std::size_t input_limit=256u*1024u*1024u;
constexpr unsigned instruction_limit=20'000'000;
void help() {
    std::cout<<"nova-open --elf <plain PPC64 ELF>\nNo disc, container, or external module loading.\n"
             <<"Optional: NOVA_OPEN_WATCH_WORD=<aligned hex RAM address> (interpreter; no word values).\n";
}
std::vector<uint8_t> read_plain(const fs::path& path) {
    if(!fs::is_regular_file(path)) throw std::runtime_error("expected one regular plain ELF file");
    std::ifstream f(path,std::ios::binary);
    if(!f) throw std::runtime_error("could not open ELF");
    std::array<unsigned char,7> magic{};
    constexpr std::array<unsigned char,7> required{0x7f,'E','L','F',2,2,1};
    if(!f.read(reinterpret_cast<char*>(magic.data()),magic.size()) || magic!=required)
        throw std::runtime_error("expected a plain big-endian ELF64; other input formats are not supported");
    f.seekg(0,std::ios::end);
    const auto end=f.tellg();
    if(end<std::streamoff(64) || end>std::streamoff(input_limit))
        throw std::runtime_error("ELF size is outside the supported range");
    std::vector<uint8_t> bytes(static_cast<std::size_t>(end));
    f.seekg(0);
    if(!f.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("could not read the complete ELF");
    return bytes;
}
int run(const fs::path& flag,const fs::path* path) try {
    if(!path && (flag=="--help" || flag=="-h")) {help();return 0;}
    if(flag!="--elf" || !path) {help();return 2;}
    nova::HybridModuleManager modules;
    auto image=read_plain(*path);
    auto cpu=nova::load_elf(image,&modules);
    std::cout<<"PPU entry 0x"<<std::hex<<cpu.pc<<" TOC 0x"<<cpu.gpr[2]<<std::dec<<'\n'<<std::flush;
    try {
        const auto status=nova::execute(cpu,instruction_limit,&modules);
        std::cout<<"PPU exit: "<<status<<'\n';
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<"Stopped at PC=0x"<<std::hex<<cpu.pc<<" lr=0x"<<cpu.lr<<" r3=0x"<<cpu.gpr[3]<<std::dec<<"\nnova-open: "<<e.what()<<'\n';
        return 1;
    }
} catch(const std::exception& e) {
    std::cerr<<"nova-open: "<<e.what()<<'\n';
    return 1;
}
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
    if(argc==2) return run(fs::path(argv[1]),nullptr);
    if(argc==3) {const fs::path path(argv[2]);return run(fs::path(argv[1]),&path);}
    help();return 2;
}
