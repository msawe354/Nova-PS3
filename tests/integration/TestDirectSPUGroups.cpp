#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string_view>
#include <vector>
namespace {
using U=uint32_t;
using Bytes=std::vector<uint8_t>;
void word(Bytes& b,U at,U v){for(U i=0;i<4;i++)b.at(at+i)=uint8_t(v>>(24-8*i));}
constexpr U entry=0x100,fail=0x900,ga=0xa00,ta=0xa20,args=0xa40,imgs=0xb00,
    segs=0xc00,group=0xd00,ids=0xd10,cause=0xd30,status=0xd34,out=0xd40;
struct Driver{
    Bytes data=Bytes(0x3000); U pc=entry;
    void emit(U op){word(data,pc,op);pc+=4;}
    void li(U r,U v){emit((14u<<26)|(r<<21)|(v&65535));}
    void sw(U r,U at){emit((36u<<26)|(r<<21)|at);}
    void lw(U r,U at){emit((32u<<26)|(r<<21)|at);}
    void sc(U n){li(11,n);emit(0x44000002);}
    void eq(U r,U v){emit((11u<<26)|(r<<16)|(v&65535));emit(0x40820000|((fail-pc)&0xfffc));}
    void ok(){eq(3,0);}
    void val(U at,U v){lw(7,at);eq(7,v);}
    void err(U v){emit(0x6c630000|(v>>16));eq(3,v&65535);}
};
struct SpuCode {
    std::vector<U> ops;
    void emit(U op){ops.push_back(op);}
    void li(U r,U v){if(v<=0x3ffff)emit((0x210u<<21)|(v<<7)|r);
        else {emit((0x208u<<21)|((v>>16)<<7)|r);emit((0x304u<<21)|((v&65535)<<7)|r);}}
    void wr(U ch,U r){emit((0x10du<<21)|(ch<<7)|r);}
    void send(U ch,U v){li(50,v);wr(ch,50);}
    void rd(U ch,U r){emit((0xdu<<21)|(ch<<7)|r);}
    void exit(U r,U code){wr(28,r);emit(code);}
    void write(Driver& d,U idx){
        const U img=imgs+16*idx,table=segs+32*idx,code=0x1000+0x800*idx;
        // Public user-provided sysSpuImage: one COPY and one FILL descriptor.
        word(d.data,img+4,0x3000);word(d.data,img+8,table);word(d.data,img+12,2);
        word(d.data,table,1);word(d.data,table+4,0x3000);word(d.data,table+8,0x200);word(d.data,table+12,code);
        word(d.data,table+16,2);word(d.data,table+20,0x8000);word(d.data,table+24,0x10);word(d.data,table+28,7);
        for(U i=0;i<ops.size();i++)word(d.data,code+4*i,ops[i]);
    }
};
void make(bool group_exit,const char* file){
    Driver d;word(d.data,0,0x7f454c46);word(d.data,4,0x02020100);
    word(d.data,16,0x00020015);word(d.data,20,1);word(d.data,28,entry);
    word(d.data,36,64);word(d.data,52,0x00400038);word(d.data,56,0x00010000);
    word(d.data,64,1);word(d.data,68,7);word(d.data,100,d.data.size());word(d.data,108,d.data.size());
    word(d.data,args,0xdeadbeef);word(d.data,args+4,5);word(d.data,args+8,20);word(d.data,args+12,17);
    word(d.data,cause,0xffffffff);word(d.data,status,0xffffffff);
    SpuCode a;a.rd(3,5);a.emit((0x1fcu<<21)|(4u<<14)|(3u<<7)|6); // ROTQBYI: low uint32 of arg0
    a.emit((0xc0u<<21)|(5u<<14)|(6u<<7)|6);a.exit(6,0x102);a.write(d,0);
    SpuCode b;
    // The guest PPU reaches its blocking join before this producer can exit.
    b.li(19,2048);b.emit((0x1cu<<24)|(1023u<<14)|(19u<<7)|19);
    b.emit((0x108u<<21)|(0xffffu<<7)|19);
    if(group_exit){b.li(6,42);b.exit(6,0x101);}
    else{
        b.li(5,0x8000);b.emit((0x34u<<24)|(5u<<7)|6); // LQD: consume the FILL
        b.emit((0x1fcu<<21)|(4u<<14)|(4u<<7)|7); // both halves of the second u64 argument
        b.emit((0xc0u<<21)|(4u<<14)|(7u<<7)|7);
        b.emit((0x1fcu<<21)|(4u<<14)|(7u<<7)|7); // place the preferred word at DMA low offset 12
        b.li(8,0x9000);b.emit((0x24u<<24)|(8u<<7)|7);
        b.send(16,0x900c);b.send(18,0xf005400c);b.send(19,4);b.send(20,0);b.send(21,0xa2);b.exit(6,0x102);
    }b.write(d,1);
    d.li(3,2);d.li(4,0);d.sc(169);d.ok();
    d.li(3,group);d.li(4,2);d.li(5,100);d.li(6,ga);d.sc(170);d.ok();
    // A late out-of-LS fill must not publish the first thread or its ID.
    word(d.data,ids,99);d.li(9,-1);d.sw(9,segs+20);
    d.li(3,ids);d.lw(4,group);d.li(5,0);d.li(6,imgs);d.li(7,ta);d.li(8,args);
    d.sc(172);d.err(0x80010002);d.val(ids,99);
    d.emit((24u<<26)|(0u<<21)|(9u<<16)|0x8000); // ori r9,r0,0x8000; r0 is zero
    d.sw(9,segs+20);
    for(U i=0;i<2;i++){
        if(i){d.lw(3,group);d.sc(173);d.err(0x8001000f);}
        d.li(3,ids+4*i);d.lw(4,group);d.li(5,i);d.li(6,imgs+16*i);d.li(7,ta);d.li(8,args);
        d.sc(172);d.ok();
    }
    for(U attempt=0;attempt<2;attempt++){
    d.lw(3,group);d.sc(173);d.ok();
    d.lw(3,group);d.sc(171);d.err(0x8001000a);
    d.lw(3,group);d.li(4,cause);d.li(5,-4);d.sc(178);d.err(0x8001000d);
    if(!attempt){d.lw(7,cause);d.eq(7,-1);}
    d.lw(3,group);d.li(4,cause);d.li(5,status);d.sc(178);d.ok();
    d.val(cause,group_exit?1:2);d.val(status,group_exit?42:0);
    if(!group_exit)for(U i=0;i<2;i++){d.lw(3,ids+4*i);d.li(4,out+4*i);d.sc(165);d.ok();d.val(out+4*i,i?7:42);}
    }
    d.lw(3,group);d.sc(171);d.ok();
    // Recreate even after the scheduler is released. The old ID must not
    // refer to the newly initialized worker in the same slot.
    d.li(3,group);d.li(4,1);d.li(5,100);d.li(6,ga);d.sc(170);d.ok();
    d.li(3,out);d.lw(4,group);d.li(5,0);d.li(6,imgs);d.li(7,ta);d.li(8,args);d.sc(172);d.ok();
    d.lw(3,ids);d.li(4,0);d.li(5,1);d.sc(184);d.err(0x80010005);
    d.lw(3,group);d.sc(171);d.ok();
    d.li(3,42);d.sc(3);d.pc=fail;d.li(3,35);d.sc(3);
    std::ofstream f(file,std::ios::binary);f.write(reinterpret_cast<const char*>(d.data.data()),d.data.size());if(!f)throw std::runtime_error("cannot write open fixture");
}
}
int main()try{make(false,"direct-spu-threads.elf");make(true,"direct-spu-group-exit.elf");}
catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
