// Freestanding open PPC64 guest. Draw projective geometry and verify all pixels in guest VRAM.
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
static u32 halves(u32 x){return (x>>16)|(x<<16);}
unsigned nova_scene(unsigned control_case) {
    const u32 io=0x100000,src=(0x1bu<<8)|2u;
    u32 desc=0,conf[6],end=0;
    if(sysmodule_load(0x10)||gcm_init(&desc,65536,io,io)||gcm_flip_mode(1)||
       gcm_display(0,0,32,8,4)||gcm_flip_handler(flip_descriptor)||gcm_config(conf)) return 10;
    volatile u32* fifo=(volatile u32*)(addr)io;
    volatile u32* v=(volatile u32*)(addr)(io+0xe000);
    volatile u32* color=(volatile u32*)(addr)conf[0];
    volatile u32* fragment=(volatile u32*)(addr)(conf[0]+0x20000);
    volatile u32* ctrl=(volatile u32*)gcm_control();
    // Same screen-space triangle in both runs; clip W is 1, 2, 2.
    const u32 points[]={0xbf800000,0xbf800000,0,0x3f800000,0x40c00000,0xc0000000,0,0x40000000,
                        0xc0000000,0x40c00000,0,0x40000000};
    for(u32 i=0;i<12;i++) v[i]=points[i];
    if(control_case==2) {
        // Independent fog curve: F = 2^-((log2 4) * WPOS.w). Exercise both
        // scalar fragment instructions on a gradient, not just matching constants.
        const u32 all=15u<<9,id=0xe4u<<9,always=7u<<18;
        const u32 program[]={
            (29u<<24)|all|2,always|id|2,0,0,0x40800000,0,0,0, // LG2 R1, {4,..}
            (2u<<24)|all,always|(255u<<9)|(1u<<17)|1,id|4,0,   // MUL R0,-WPOS.w,R1
            (28u<<24)|all|1,always|id,0,0                      // EX2 R0,R0.x
        };
        for(u32 i=0;i<sizeof(program)/sizeof(program[0]);i++) fragment[i]=halves(program[i]);
    } else {
        // Negative control substitutes MOV instead of RCP without changing the oracle.
        fragment[0]=halves(((control_case?1u:26u)<<24)|(15u<<9)|1);
        fragment[1]=halves((7u<<18)|(255u<<9)|1);fragment[2]=halves(6u<<28);fragment[3]=0;
    }
    HEAD(0xb80,4);WORD((1u<<30)|(63u<<15));WORD((1u<<22)|(src>>9));WORD((src&511)<<23);WORD((15u<<13)|1);
    ONE(0x8e4,0x20001);ONE(0x1d60,0x40);
    HEAD(0x200,5);WORD(8u<<16);WORD(4u<<16);WORD(0x108);WORD(32);WORD(0);
    ONE(0x220,1);ONE(0x324,0x01010101);HEAD(0x8c0,2);WORD(8u<<16);WORD(4u<<16);
    HEAD(0xa20,2);WORD(0x40800000);WORD(0x40000000);
    HEAD(0xa30,3);WORD(0x40800000);WORD(0x40000000);WORD(0x3f800000);
    ONE(0x1680,0x8000e000);ONE(0x1740,0x1042);ONE(0x1d90,0xff102030);ONE(0x1d94,0xf0);
    ONE(0x1808,5);ONE(0x1814,0x02000000);ONE(0x1808,0);ONE(0xe920,0);
    ctrl[0]=end*4;
    for(u32 spin=0;flip_count!=1;spin++) if(spin>50000) return 15;
    // round(255 * 2^(-k/32)) at odd k = 35,37,...,61. The host checks the
    // same scanout independently with floating-point exp2, not this table.
    const unsigned char curve[]={119,114,110,105,100,96,92,88,84,81,77,74,71,68};
    for(u32 y=0;y<4;y++) for(u32 x=0;x<8;x++) {
        const u32 k=64-(2*x+1)-2*(2*y+1);
        const u32 expect=control_case==2?curve[(k-35)/2]:(255u*16+k/2)/k;
        if(color[8*y+x]!=expect*0x01010101u) return 51;
    }
    return 42;
}
