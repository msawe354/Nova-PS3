#include "cpu/ppu/PPU.hpp"
#include <stdexcept>
int main() {
    nova::Ppu p(8192);
    p.pages.protect(4096,4096,0);
    const auto ds=[](unsigned opc,unsigned rt,unsigned ra,int displacement,unsigned xo) {
        return (opc<<26)|(rt<<21)|(ra<<16)|(static_cast<unsigned>(displacement)&0xfffc)|xo;
    };
    auto run=[&](unsigned op){p.pc=0;p.store(0,op);p.step();};
    // RA=0 is literal zero; target sign-extends the last four mapped bytes.
    p.gpr[0]=13;p.store(4092,0x81234567);const auto cr=p.cr;
    run(ds(58,3,0,4092,2));
    if(p.gpr[3]!=0xffffffff81234567ull||p.gpr[0]!=13||p.cr!=cr) return 1;
    // Negative DS displacement, ordinary positive input and RA=RT (no update).
    p.gpr[4]=4092;p.store(4088,0x12345678);
    run(ds(58,4,4,-4,2));if(p.gpr[4]!=0x12345678ull) return 2;
    p.gpr[4]=4096;p.gpr[3]=90;
    try {run(ds(58,3,4,0,2));return 3;} catch(const std::out_of_range&) {}
    if(p.gpr[3]!=90||p.gpr[4]!=4096) return 4;
    for(auto op:{ds(58,3,4,0,3),ds(62,3,4,0,2),ds(62,3,4,0,3)}) {
        try {run(op);return 5;} catch(const std::runtime_error&) {}
    }
}
