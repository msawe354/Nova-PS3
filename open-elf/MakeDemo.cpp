// Original NOVA fixture: a minimal ELF containing three PPC64 instructions.
#include <array>
#include <cstdint>
#include <fstream>
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    std::array<unsigned char,0x10c> b{};
    auto be=[&](unsigned offset,uint64_t value,unsigned len){
        while(len){b[offset+--len]=static_cast<unsigned char>(value);value>>=8;}
    };
    be(0,0x7f454c46020201ull,7);be(16,2,2);be(18,21,2);be(20,1,4);
    be(24,0x10000,8);be(32,64,8);be(52,64,2);be(54,56,2);be(56,1,2);
    be(64,1,4);be(68,5,4);be(72,0x100,8);be(80,0x10000,8);be(88,0x10000,8);
    be(96,12,8);be(104,12,8);be(112,0x100,8);
    be(0x100,0x3860002a,4);be(0x104,0x39600003,4);be(0x108,0x44000002,4);
    std::ofstream out(argv[1],std::ios::binary);
    out.write(reinterpret_cast<const char*>(b.data()),b.size());out.close();
    return out?0:1;
}
