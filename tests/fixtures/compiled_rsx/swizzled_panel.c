// Original freestanding PPC64 fixture: indexed panel with packed color and Morton ARGB texture.
typedef unsigned u32;
typedef unsigned long addr;
extern u32 sysmodule_load(u32),gcm_init(u32*,u32,u32,u32),gcm_flip_mode(u32);
extern u32 gcm_display(u32,u32,u32,u32,u32),gcm_flip_handler(const u32*),gcm_config(u32*);
extern addr gcm_control(void);
extern const u32 flip_descriptor[];
volatile u32 flip_count;
#define WORD(x) do {fifo[end++]=(x);} while(0)
#define HEAD(m,n) WORD(((u32)(n)<<18)|(m))
#define ONE(m,x) do {HEAD(m,1); WORD(x);} while(0)
static u32 argb(u32 x,u32 y){return 0xff000009u|((31*x+13)<<16)|((53*y+23)<<8);}
unsigned nova_scene(unsigned mode) {
    const u32 io=0x100000,src=(0x1bu<<8)|2u,all=15u<<9,id=0xe4u<<9,always=7u<<18;
    u32 desc=0,conf[6],end=0;
    if(sysmodule_load(0x10)||gcm_init(&desc,65536,io,io)||gcm_flip_mode(1)||
       gcm_display(0,0,32,8,4)||gcm_flip_handler(flip_descriptor)||gcm_config(conf)) return 10;
    volatile u32* fifo=(volatile u32*)(addr)io;
    volatile u32* local=(volatile u32*)(addr)conf[0];
    volatile u32* ctrl=(volatile u32*)gcm_control();
    for(u32 y=0;y<4;y++) for(u32 x=0;x<8;x++) {
        const u32 slot=(x&1)|((y&1)<<1)|((x&2)<<1)|((y&2)<<2)|((x&4)<<2);
        local[0x40000/4+slot]=argb(x,y);
        local[8*y+x]=((17+8*y+x)<<24)|0x123456; // distinct unused X bytes
    }
    for(u32 i=0;i<4;i++) {
        const u32 h=i==1||i==2,v=i>=2;
        volatile u32* a=local+0x30000/4+i*6;
        a[0]=h?0x3f800000:0xbf800000;a[1]=v?0x3f800000:0xbf800000;a[2]=0;
        a[3]=0xffff00ff; // RGBA8: vertex tint suppresses only blue.
        a[4]=h?0x3f800000:0;a[5]=v?0x3f800000:0;
    }
    local[0x30100/4]=0x00000001;local[0x30100/4+1]=0x00020000;local[0x30100/4+2]=0x00020003;
    const u32 fp[]={(23u<<24)|(4u<<13)|all|2u,always|id|1u,0,0,
                    (2u<<24)|(1u<<13)|all|1u,always|id|1u,id|4u,0};
    for(u32 i=0;i<8;i++) local[0x20000/4+i]=(fp[i]>>16)|(fp[i]<<16);
    const u32 attrib[]={0,3,8},varying[]={0,1,7};
    HEAD(0xb80,12);
    for(u32 i=0;i<3;i++) {
        WORD((1u<<30)|(63u<<15));WORD((1u<<22)|(attrib[i]<<8)|(src>>9));
        WORD((src&511)<<23);WORD((15u<<13)|(varying[i]<<2)|(i==2));
    }
    ONE(0x8e4,0x20001);ONE(0x1d60,0x40);
    HEAD(0x200,5);WORD(8u<<16);WORD(4u<<16);WORD(mode==2?0x105:0x108);WORD(32);WORD(0);
    ONE(0x220,1);ONE(0x324,0x01010101);HEAD(0x8c0,2);WORD(8u<<16);WORD(4u<<16);
    HEAD(0xa20,2);WORD(0x40800000);WORD(0x40000000);
    HEAD(0xa30,3);WORD(0x40800000);WORD(0x40000000);WORD(0x3f800000);
    ONE(0x1680,0x30000);ONE(0x168c,0x3000c);ONE(0x16a0,0x30010);
    ONE(0x1740,0x1832);ONE(0x174c,0x1844);ONE(0x1760,0x1822);
    HEAD(0x1a00,3);WORD(0x40000);WORD(0x18521);WORD(0x101);
    ONE(0x1a0c,0x80000000);ONE(0x1a10,0xaae4);ONE(0x1a14,0x01010000);ONE(0x1a18,0x00080004);
    ONE(0x1840,0x100000|(mode?32:0)); // descriptor depth and nominal pitch (not a stride)
    HEAD(0x181c,2);WORD(0x30100);WORD(0x10); // local big-endian 16-bit indices
    ONE(0x1d90,0xff102030);ONE(0x1d94,0xf0);
    ONE(0x1808,5);ONE(0x1824,0x05000000);ONE(0x1808,0);ONE(0xe920,0);ctrl[0]=end*4;
    for(u32 spin=0;flip_count!=1;spin++) if(spin>50000) return 15;
    for(u32 y=0;y<4;y++) for(u32 x=0;x<8;x++)
        if(local[y*8+x]!=((argb(x,y)&0x00ffff00u)|((mode==2?17+8*y+x:255u)<<24))) return 52;
    return 42;
}
