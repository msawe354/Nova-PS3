// Original PPC64 guest. Present a software-written image, without any 3D methods.
typedef unsigned u32;
typedef unsigned long addr;
extern u32 sysmodule_load(u32),gcm_init(u32*,u32,u32,u32),gcm_flip_mode(u32);
extern u32 gcm_display(u32,u32,u32,u32,u32),gcm_flip_handler(const u32*),gcm_config(u32*);
extern addr gcm_control(void);
extern const u32 flip_descriptor[];
volatile u32 flip_count;
#define WORD(x) do { fifo[end++]=(x); } while(0)
#define HEAD(m,n) WORD(((u32)(n)<<18)|(m))
#define ONE(m,v) do {HEAD(m,1);WORD(v);} while(0)
enum { WIDTH=1030, HEIGHT=4, STRIDE=1032, SOURCE=0x18000, SPITCH=1040, BG=0x3d102030 };
static u32 pixel(u32 x,u32 y,u32 seed) {
    return ((0x70+y)<<24)|(((x*23+seed*19)&255)<<16)|((y*41+7)<<8)|((x+y+seed*61)&255);
}
unsigned nova_scene(unsigned seed) {
    const u32 io=0x100000;
    u32 desc=0,conf[6],end=0;
    if(sysmodule_load(0x10)||gcm_init(&desc,65536,io,io)||gcm_flip_mode(1)||
       gcm_display(0,0,STRIDE*4,WIDTH,HEIGHT)||gcm_flip_handler(flip_descriptor)||gcm_config(conf)) return 10;
    volatile u32 *fifo=(volatile u32*)(addr)io,*local=(volatile u32*)(addr)conf[0];
    volatile u32 *ctrl=(volatile u32*)gcm_control();
    for(u32 i=0;i<STRIDE*HEIGHT;i++) local[i]=BG;
    for(u32 y=0;y<HEIGHT;y++) for(u32 x=0;x<SPITCH;x++)
        local[SOURCE/4+y*SPITCH+x]=pixel(x,y,seed);
    const u32 dx=seed?1020:0,dy=seed?1:0, sx=seed?5:0,sy=seed?1:0;
    const u32 width=seed?9:WIDTH,height=seed?2:HEIGHT;
    ONE(0xc184,0xfeed0000);ONE(0x6188,0xfeed0000);ONE(0xc198,0x313371c3);
    for(u32 done=0;done<width;) {
        u32 left=(dx+done)&1023,block=dx+done-left;
        u32 w=width-done;if(w>1024-left) w=1024-left;
        const u32 input_width=w<16?16:((w+1)&~1u);
        ONE(0x630c,block*4);
        HEAD(0x6300,2);WORD(10);WORD((STRIDE*4<<16)|(STRIDE*4));
        HEAD(0xc2fc,9);WORD(1);WORD(4);WORD(3);
        WORD((dy<<16)|left);WORD((height<<16)|w);WORD((dy<<16)|left);WORD((height<<16)|w);
        WORD(1u<<20);WORD(1u<<20);
        HEAD(0xc400,4);WORD((height<<16)|input_width);WORD((2u<<16)|(SPITCH*4));
        WORD(SOURCE+4*(SPITCH*sy+sx+done));WORD(0);done+=w;
    }
    ONE(0xe920,0);ctrl[0]=end*4;
    for(u32 spin=0;flip_count!=1;spin++) if(spin>100000) return 15;
    for(u32 y=0;y<HEIGHT;y++) for(u32 x=0;x<STRIDE;x++) {
        u32 expected=BG;
        if(x>=dx&&x<dx+width&&y>=dy&&y<dy+height) expected=pixel(x-dx+sx,y-dy+sy,seed);
        if(local[y*STRIDE+x]!=expected) return 52;
    }
    return 42;
}
