#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <string_view>
#include <vector>

// Generated stand-alone PPC64 ELF: parent holds one guest word, creates
// two contending PPU threads and joins both. No host shim seeds the lock.
namespace {
using U=uint32_t;
constexpr U entry=0x100,child=0x900,fail=0xd00,proc=0x1000,imp=0x1050,
    name=0x1100,nids=0x1120,addresses=0x1160,stubs=0x1200,desc=0x1400,
    lock=0x1500,owner=0x1504,counter=0x1508,attempt=0x1520,tid=0x1560,result=0x1580;
enum Import {init,acquire,trylock,unlock,create,join};
struct Guest {
    std::vector<uint8_t> bytes=std::vector<uint8_t>(0x2000);
    U pc=entry;bool sparse{};
    static constexpr U sparse_base=0x11000000,sparse_word=0x1d00;
    void word(U at,U x){for(U i=0;i<4;i++)bytes.at(at+i)=uint8_t(x>>(24-8*i));}
    void emit(U x){word(pc,x);pc+=4;}
    void li(U r,U value){emit(0x38000000u|(r<<21)|(value&65535));}
    void lw(U r,U addr,U base=0){emit(0x80000000u|(r<<21)|(base<<16)|addr);}
    void sw(U r,U addr,U base=0){emit(0x90000000u|(r<<21)|(base<<16)|addr);}
    void eq(U r,U value){
        emit(0x6c000000u|(r<<21)|(12u<<16)|(value>>16));
        emit(0x280c0000u|(value&65535));emit(0x40820000u|((fail-pc)&0xfffc));
    }
    void value(U addr,U v){
        if(sparse && (addr==lock || addr==lock-4)){
            emit(0x3d200000u|(sparse_base>>16));lw(8,sparse_word-(lock-addr),9);
        }else lw(8,addr);
        eq(8,v);
    }
    void call(Import i){emit(0x48000001u|((stubs+4*i-pc)&0x03fffffc));}
    void use(Import i){
        if(sparse){emit(0x3c600000u|(sparse_base>>16));emit(0x60630000u|sparse_word);}
        else li(3,lock);
        call(i);
    }
    void sc(U nr){li(11,nr);emit(0x44000002);}
};
}
int make(bool sparse){
    Guest g;g.sparse=sparse;
    g.word(0,0x7f454c46);g.word(4,0x02020100);g.word(16,0x00020015);g.word(20,1);
    g.word(28,entry);g.word(36,64);g.word(52,0x00400038);g.word(56,0x00020000);
    g.word(64,1);g.word(68,7);g.word(100,g.bytes.size());g.word(108,g.bytes.size());
    if(sparse){
        // Third PT_LOAD: a small high VA, not an enormous dense allocation.
        g.word(56,0x00030000);g.word(176,1);g.word(180,6);g.word(188,0x1c00);
        g.word(196,Guest::sparse_base+0x1c00);g.word(220,0x200);g.word(212,0x200);
        g.word(Guest::sparse_word,0xdeadc0de);g.word(Guest::sparse_word-4,0xc001cafe);
    }
    g.word(120,0x60000002);g.word(140,proc);g.word(164,32);
    g.word(proc,32);g.word(proc+4,0x1b434cec);g.word(proc+24,imp);g.word(proc+28,imp+44);
    constexpr std::array ids={0x8c2bb498u,0xa285139du,0x722a0254u,0x5267cb35u,0x24a1ea07u,0x13b1aadau};
    constexpr std::string_view lib="sysPrxForUser";
    std::copy(lib.begin(),lib.end(),g.bytes.begin()+name);
    g.word(imp,0x2c000001);g.word(imp+4,ids.size());g.word(imp+16,name);
    g.word(imp+20,nids);g.word(imp+24,addresses);
    for(U i=0;i<ids.size();i++){g.word(nids+4*i,ids[i]);g.word(addresses+4*i,stubs+4*i);g.word(stubs+4*i,0x4e800020);}
    g.word(desc,child);g.word(lock,0xbaadbeef);g.word(lock-4,0xc001cafe);
    g.use(init);g.value(lock,0);g.value(lock-4,0xc001cafe);
    g.use(trylock);g.eq(3,0);g.use(trylock);g.eq(3,0x8001000a);
    for(U i=0;i<2;i++){
        g.li(3,tid+8*i);g.li(4,desc);g.li(5,attempt+4*i);g.li(6,1001);
        g.li(7,0x4000);g.li(8,1);g.call(create);g.eq(3,0);
    }
    g.sc(43); // allow both waiters to reach the contended blocking import
    g.value(attempt,1);g.value(attempt+4,1);g.value(counter,0);g.value(owner,0);
    g.use(unlock);
    for(U i=0;i<2;i++){
        g.lw(3,tid+4+8*i);g.li(4,result+8*i);g.call(join);g.eq(3,0);
        g.value(result+4+8*i,42);
    }
    g.value(counter,2);g.value(owner,0);g.use(trylock);g.eq(3,0);g.use(unlock);
    g.value(lock,0);g.value(lock-4,0xc001cafe);g.li(3,42);g.sc(3);
    g.pc=child;g.emit(0x7c7f1b78); // mr r31,r3: unique progress word
    g.use(trylock);g.eq(3,0x8001000a);g.li(8,1);g.sw(8,0,31);
    g.use(acquire);g.value(owner,0);g.sw(31,owner);g.sc(43);
    g.lw(8,owner);g.emit(0x7c08f800u);g.emit(0x40820000u|((fail-g.pc)&0xfffc)); // cmpw r8,r31
    g.lw(8,counter);g.emit(0x39080001);g.sw(8,counter);g.li(8,0);g.sw(8,owner);
    g.use(unlock);g.li(3,42);g.sc(41); // exit this thread, not the process
    g.pc=fail;g.li(3,35);g.sc(3);
    std::ofstream f(sparse?"open-spinlock-sparse.elf":"open-spinlock.elf",std::ios::binary);
    f.write(reinterpret_cast<const char*>(g.bytes.data()),g.bytes.size());
    return !f;
}

int main(){return make(false) || make(true);}
