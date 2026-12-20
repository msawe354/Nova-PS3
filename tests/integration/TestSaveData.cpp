#include "hle/HLEModule.hpp"
#include "hle/storage/SaveSession.hpp"
#include "core/Emulator.hpp"
using namespace nova;
int main() {
    Ppu p(32768);
    p.store(128,0x53415645);
    p.store(192,1024); p.store(196,12);
    p.store(200,2048); p.store(204,34);
    p.store(256+4,4); p.store(256+32,224); p.store(256+36,4096);
    p.store(384,0x54455354); p.store(512,0x12345678);
    auto begin=[&](bool write) {
        p.gpr[1]=30000;p.gpr[2]=72;p.lr=4092;
        p.gpr[3]=0;p.gpr[4]=128;p.gpr[5]=0;p.gpr[6]=256;
        p.gpr[7]=192;p.gpr[8]=200;p.gpr[10]=42;
        resolve_hle("cellSysutil",write?0x8b7ed64b:0xfbd5c856)(p);
        if(p.pc!=1024 || p.lr!=save_return_pc || p.load(p.gpr[3]+16)!=42 || p.gpr[2]!=12)
            throw std::runtime_error("status callback");
    };
    auto complete=[&](unsigned code) {
        p.store(p.gpr[3],code);
        p.pc=p.lr;
        resume_save(p);
    };
    auto file=[&](unsigned action,unsigned ptr,unsigned capacity=4) {
        if(p.pc!=2048 || p.gpr[2]!=34) throw std::runtime_error("file callback");
        auto out=p.gpr[5];
        p.store(out,action); p.store(out+8,1); p.store(out+28,384);
        p.store(out+36,4);p.store(out+40,capacity);p.store(out+44,ptr);
        complete(0);
    };
    begin(false);
    if(!p.load(p.gpr[4]+4)) return 1;
    complete(1);
    if(p.pc!=4092 || p.gpr[3] || p.gpr[1]!=30000 || p.gpr[2]!=72) return 2;
    begin(true);complete(0);file(1,512);
    if(p.load(p.gpr[4])!=4) return 3;
    complete(1);
    begin(true);complete(0);file(1,516);complete(-1);
    if(p.gpr[3]!=0x8002b401) return 4;
    begin(false);
    if(p.load(p.gpr[4]+4) || p.load(p.gpr[4]+1632)!=1 || p.load(4096+12)!=4 ||
       p.load(4096+40)!=0x54455354) return 5;
    complete(0);file(0,520);
    if(p.load(520)!=0x12345678) return 6;
    complete(1);
    begin(false);complete(0);file(0,520,3);
    if(p.gpr[3]!=0x8002b404) return 7;
    // Execute the guest's status callback and then exit through a bound import.
    begin(false);
    p.store(1024,0x38c00001); // li r6,1
    p.store(1028,0x90c30000); // stw r6,0(r3)
    p.store(1032,0x4e800020); // blr
    p.store(4092,0x38600007); // li r3,7
    HybridModuleManager modules;
    modules.bind(4096,"sysPrxForUser",0xe6f2c1e7);
    if(execute(p,32,&modules)!=7 || p.gpr[1]!=30000 || p.gpr[2]!=72) return 8;
}
