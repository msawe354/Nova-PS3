#include "scheduler/guest/SpursScheduler.hpp"
#include <iostream>
namespace {
using U=uint32_t;
void check(bool v,const char* why){if(!v) throw std::runtime_error(why);}
struct Code {
    nova::Spu& s;U end{},temp=8;
    void emit(U x){for(int i=0;i<4;i++)s.ls[end++]=uint8_t(x>>(24-8*i));}
    void wr(U ch,U v){s.reg[temp][0]=v;emit((0x10du<<21)|(ch<<7)|temp++);}
    void rd(U ch,U r){emit((0xdu<<21)|(ch<<7)|r);}
    void dma(U cmd,U local,U address,U size){wr(16,local);wr(18,address);wr(19,size);wr(20,1);wr(21,cmd);}
    void run(nova::Ppu& p){for(int i=0;i<128 && s.pc<end;i++){s.step(&p);if(s.waiting) break;}}
};
}
int main() try {
    nova::Ppu p(65536);p.sysutil.scheduler=std::make_shared<nova::SpursScheduler>();
    auto& g=p.sysutil.scheduler->groups[0x900];auto& other=p.sysutil.scheduler->groups[0x100];
    g.workers.resize(2);other.workers.resize(2);
    constexpr U id0=0xf0000000u,id1=0xf0100000u;
    Code send{g.workers[0].spu},receive{g.workers[1].spu};
    auto& a=send.s;auto& b=receive.s;
    for(U i=0;i<16384;++i) a.ls[0x8000+i]=uint8_t((i*37)^(i>>6));
    a.store_quad(0x500,{0,0,0,0x12});b.store_quad(0x500,{0,0,0,0x34});
    // Guest 0 posts 16 KB of data followed by a four-byte PUT to peer SNR1.
    // Guest 1 explicitly GETs a second slice, echoes all bytes, then rings SNR2.
    receive.rd(3,4);receive.dma(0x40,0x2000,id0+0x80a0,128);
    receive.dma(0x20,0x10000,id0+0x18000,16384);
    receive.dma(0x22,0x50c,id0+0x5c00c,4);
    send.dma(0x20,0x8000,id1+0x10000,16384);
    send.dma(0x22,0x50c,id1+0x5400c,4);send.rd(4,5);
    receive.run(p);check(b.waiting && !b.pc,"receiver must wait before peer PUT");
    send.run(p);check(a.waiting && !a.reg[5][0],"sender must wait for return signal");
    receive.run(p);send.run(p);
    check(!a.waiting && !b.waiting && a.reg[5][0]==0x34 && b.reg[4][0]==0x12 &&
          std::equal(a.ls.begin()+0x8000,a.ls.begin()+0xc000,b.ls.begin()+0x10000) &&
          std::equal(a.ls.begin()+0x8000,a.ls.begin()+0xc000,a.ls.begin()+0x18000) &&
          std::equal(a.ls.begin()+0x80a0,a.ls.begin()+0x8120,b.ls.begin()+0x2000),
          "round-trip data, independent GET, or signal handshake incorrect");
    check(!other.workers[1].spu.signals.pending[0] && !other.workers[1].spu.word(0x10000) &&
          !p.load(0x2000),"peer DMA leaked into another group or PPU RAM");
    // A list uses the EA low nibble for short elements and advances LSA
    // by one quadword before the next element. GETL copies the same layout back.
    a.store_quad(0x600,{4,id1+0x250c,16,id1+0x2a40});
    a.store_quad(0x700,{1,2,3,0xface1020});a.store_quad(0x710,{5,6,7,8});
    send.dma(0x24,0x700,0x600,16);send.dma(0x44,0x720,0x600,16);send.run(p);
    check(b.word(0x250c)==0xface1020 && !b.word(0x2508) && b.load_quad(0x2a40)==a.load_quad(0x710) &&
          a.word(0x72c)==0xface1020 && !a.word(0x728) && a.load_quad(0x730)==a.load_quad(0x710),
          "peer scatter/gather used the wrong target, element size, or LS lane");
    using D=nova::Spu::Dma;
    // Test every natural short-transfer lane, including the final byte of LS.
    for(U size:{1u,2u,4u,8u})for(U off=0;off<16;off+=size){
        auto dst=0x3fff0+off,src=0x8000+off;
        std::fill_n(b.ls.begin()+0x3fff0,16,0x77);
        a.transfer(D::Put,p,id1+dst,src,size);
        for(U k=0;k<16;++k) check(b.ls[0x3fff0+k]==(k>=off && k<off+size?a.ls[0x8000+k]:0x77),
                                  "short peer PUT changed surrounding bytes");
        std::fill_n(a.ls.begin()+0x3000,16,0xaa);
        a.transfer(D::Get,p,id1+dst,0x3000+off,size);
        for(U k=0;k<16;++k)check(a.ls[0x3000+k]==(k>=off && k<off+size?a.ls[0x8000+k]:0xaa),
                                 "short peer GET changed surrounding bytes");
    }
    auto fail=[&](D cmd,U ea,U local,U size) {
        try{a.transfer(cmd,p,ea,local,size);}catch(const std::exception&){return true;}return false;
    };
    auto tail=b.load_quad(0x3fff0);auto src=a.load_quad(0x3000);
    check(fail(D::Put,id1+0x3fff0,0x3000,32) && fail(D::Get,id1+0x3fff0,0x3000,32) &&
          fail(D::Put,id1+0x100000+0x80,0x80,16) && fail(D::Put,id1+0x2004,0x3000,4) &&
          fail(D::Put,id1+0x5400c,0x300c,1) && fail(D::Get,id1+0x5400c,0x300c,4) &&
          b.load_quad(0x3fff0)==tail && a.load_quad(0x3000)==src && !b.signals.pending[0],
          "malformed peer transfer partially changed state");
    std::cout<<"guest SPU 16 KiB ping-pong, source GET, signal PUTs, all short lanes and bounds passed\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
