#include "core/Emulator.hpp"
#include <iostream>
#include <vector>
namespace {
using U=uint32_t;
constexpr U groups=64,bytes=48*groups,source=0x20000,output=0x24000;
constexpr U local_input=0x8000,local_output=0xa000,entry=0x3000;
constexpr U attr=0x400,task_attr=0x700,group=0x1000,set=0x2800,arg=0x300;
constexpr U job0=0x6000,job1=0x7000,tid0=0x350,tid1=0x354,rc0=0x358,rc1=0x35c;
void check(bool v,const char* why){if(!v)throw std::runtime_error(why);}
struct SpuElf {
    std::vector<U> ops;
    void emit(U op){ops.push_back(op);}
    void imm(U r,U v){
        if(v<=0x3ffff)emit((0x210u<<21)|(v<<7)|r);
        else {emit((0x208u<<21)|((v>>16)<<7)|r);if(v&65535)emit((0x304u<<21)|((v&65535)<<7)|r);}
    }
    void wr(U ch,U value){imm(50,value);emit((0x10du<<21)|(ch<<7)|50);}
    void rd(U ch,U r){emit((0xdu<<21)|(ch<<7)|r);}
    void dma(U cmd,U lsa,U ea,U size){wr(16,lsa);wr(18,ea);wr(19,size);wr(20,1);wr(21,cmd);}
    void rr(U op,U d,U a,U b){emit((op<<21)|(b<<14)|(a<<7)|d);}
    void fma(U d,U a,U b,U c){emit((14u<<28)|(d<<21)|(b<<14)|(a<<7)|c);}
    void fixed(bool from_int,U d,U a){emit(((from_int?0x1dau:0x1d8u)<<22)|((from_int?147u:165u)<<14)|(a<<7)|d);}
    void mem(bool store,U r,U base,U n){emit(((store?0x24u:0x34u)<<24)|(n<<14)|(base<<7)|r);}
    void ai(U r,int n){emit((0x1cu<<24)|((U(n)&1023)<<14)|(r<<7)|r);}
    void loop(size_t start){
        ai(10,48);ai(11,48);ai(12,-1);
        U disp=uint16_t(int(start)-int(ops.size()));emit((0x108u<<21)|(disp<<7)|12);
    }
    void save(nova::Ppu& p,U address) {
        // Original big-endian ELF32/SPU executable (one PT_LOAD).
        auto put=[&](U offset,U value){p.store(address+offset,value);};
        put(0,0x7f454c46);put(4,0x01020100);put(16,0x00020017);put(20,1);
        put(24,entry);put(28,52);put(40,0x00340020);put(44,0x10000);
        put(52,1);put(56,128);put(60,entry);put(68,U(4*ops.size()));put(72,U(4*ops.size()));put(76,5);
        for(U i=0;i<ops.size();i++)put(128+4*i,ops[i]);
    }
};
void make_producer(nova::Ppu& p,bool handoff){
    SpuElf g;g.dma(0x40,local_input,source,bytes);g.wr(22,2);g.wr(23,2);g.rd(24,7);
    g.imm(10,local_input);g.imm(11,local_output);g.imm(12,groups);
    g.imm(20,0x40000000);g.imm(21,0xbf800000);g.imm(22,0x3f000000);g.imm(23,0x3f800000);
    auto loop=g.ops.size();
    for(U k=0;k<3;k++){g.mem(false,4+k,10,k);g.fixed(true,4+k,4+k);}
    g.fma(14,4,20,23);g.fma(14,5,21,14); // x'=2x+1-y
    g.fma(15,4,22,21);g.fma(15,5,20,15);g.rr(0x2c5,15,15,6); // y'=x/2-1+2y-z
    g.rr(0x2c4,16,4,6); // z'=x+z
    for(U k=0;k<3;k++)g.mem(true,14+k,11,k);
    g.loop(loop);
    g.dma(0x20,local_output,0xf0000000+local_input,bytes);
    g.imm(30,1);g.imm(31,0x7000);g.mem(true,30,31,0);if(handoff)g.dma(0xa2,0x700c,0xf005400c,4);
    g.rd(4,3);g.emit(0);g.save(p,job1); // return peer confirmation to PPU
}
void make_consumer(nova::Ppu& p) {
    SpuElf g;g.rd(3,7);g.imm(10,local_input);g.imm(11,local_output);g.imm(12,groups);
    g.imm(20,0x3f000000);g.imm(21,0xbe800000);g.imm(22,0);
    auto loop=g.ops.size();
    for(U k=0;k<3;k++)g.mem(false,4+k,10,k);
    g.fma(14,5,20,4);g.fma(14,6,21,14); // w=x'+y'/2-z'/4
    g.rr(0x2c2,15,4,22);g.rr(0x1b0,15,15,0); // x'>0 per lane -> packed clip mask
    g.fixed(false,16,4);g.fixed(false,17,14);
    g.mem(true,16,11,0);g.mem(true,17,11,1);g.mem(true,15,11,2);g.loop(loop);
    g.dma(0x20,local_output,output,bytes);g.wr(22,2);g.wr(23,2);g.rd(24,7);
    g.imm(30,42);g.imm(31,0x7000);g.mem(true,30,31,0);g.dma(0xa2,0x700c,0xf015c00c,4);
    g.imm(3,42);g.emit(0);g.save(p,job0);
}
struct Driver {
    nova::Ppu& p;nova::HybridModuleManager imports;U at=0x10000,stub=0x14000,last=0;
    void emit(U v){p.store(at,v);at+=4;}
    void word(U r,U v){emit((15u<<26)|(r<<21)|(v>>16));emit((24u<<26)|(r<<21)|(r<<16)|(v&65535));}
    void call(const char* name,U nid,std::initializer_list<U> args,U id_source=0){
        U reg=3;for(U x:args)word(reg++,x);
        if(id_source)emit((32u<<26)|(4<<21)|id_source);
        p.store(stub,0x4e800020);imports.bind(stub,name,nid);
        emit(0x48000001|((stub-at)&0x03fffffc));stub+=16;
        emit((36u<<26)|(3<<21)|(0x380+4*last++));
    }
};
}
int main(int argc,char** argv) try {
    const bool withhold=argc==2 && std::string_view(argv[1])=="--withhold-signal";
    const bool direct=argc==2 && std::string_view(argv[1])=="--direct-start";
    if(argc>1 && !withhold && !direct)return 2;
    nova::Ppu p(512*1024);make_producer(p,!withhold);make_consumer(p);
    auto xyz=[](U index){return std::array<int,3>{8*(int((index*23)%127)-63),
        8*(int((index*47)%113)-56),8*(int((index*59)%107)-53)};};
    for(U n=0;n<groups;n++)for(U i=0;i<4;i++)for(U k=0;k<3;k++)
        p.store(source+48*n+16*k+4*i,U(xyz(4*n+i)[k]));
    p.store(output-4,0xfeed1234);p.store(output+bytes,0xabcd9876);
    std::fill(p.memory.begin()+output,p.memory.begin()+output+bytes,0xa5);
    Driver d{p};
    d.call("cellSysmodule",0x32267a31,{10});
    if(direct)d.call("cellSpurs",0xacfc8dbc,{group,2,100,1001,1});
    else {
        d.call("cellSpurs",0x95180230,{attr,1,0,2,100,1001,1});
        d.call("cellSpurs",0xaa6269a8,{group,attr});
    }
    d.call("cellSpurs",0xc2acdf43,{task_attr,0});
    d.call("cellSpurs",0x4a6465e3,{group,set,task_attr});
    d.call("cellSpurs",0xe14ca62d,{set,tid0,job0,arg,0});
    d.call("cellSpurs",0xe14ca62d,{set,tid1,job1,arg,0});
    d.call("cellSpurs",0xa7a94892,{set,0,rc0},tid0);
    d.call("cellSpurs",0xa7a94892,{set,0,rc1},tid1);
    d.emit((32u<<26)|(3<<21)|rc1);d.word(11,3);d.emit(0x44000002);
    p.pc=0x10000;p.gpr[1]=0x70000;
    if(withhold) {
        bool blocked=false;
        try {nova::execute(p,12000,&d.imports);}
        catch(const std::runtime_error& e){blocked=std::string_view(e.what()).find("SPURS event wait exhausted instruction budget")!=std::string_view::npos;}
        check(blocked && !p.load(rc0) && !p.load(rc1) &&
              std::all_of(p.memory.begin()+output,p.memory.begin()+output+bytes,[](auto v){return v==0xa5;}),
              "consumer or join made progress without producer's signal");
        std::cout<<"without peer signal the consumer stays blocked; no output or PPU join result\n";return 0;
    }
    auto code=nova::execute(p,40000,&d.imports);
    check(code==42 && p.load(rc0)==42 && p.load(rc1)==42 && p.load(tid0)!=p.load(tid1),
          "PPU failed to join two distinct SPURS tasks with result 42");
    for(U i=0;i<d.last;i++)check(!p.load(0x380+4*i),"a guest import failed");
    unsigned positive=0;
    for(U n=0;n<groups;n++){
        U mask=0;
        for(U i=0;i<4;i++){
            auto [x,y,z]=xyz(4*n+i);int X=2*x+256-y,Y=x/2-256+2*y-z,Z=x+z,W=X+Y/2-Z/4;
            check(p.load(output+48*n+4*i)==U(X) && p.load(output+48*n+16+4*i)==U(W),"wrong guest transformed vertex");
            mask=(mask<<1)|U(X>0);positive+=X>0;
        }
        check(p.load(output+48*n+32)==mask && !p.load(output+48*n+36) &&
              !p.load(output+48*n+40) && !p.load(output+48*n+44),"wrong packed clip mask");
    }
    check(positive && positive<4*groups && p.load(output-4)==0xfeed1234 && p.load(output+bytes)==0xabcd9876,
          "one-sided test or DMA range spill");
    std::cout<<groups*4<<" synthetic vertices; two guest SPU ELFs, PPU imports/joins, "<<positive<<" positive-x lanes; both exits 42\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
