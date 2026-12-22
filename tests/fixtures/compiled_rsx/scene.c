// Original freestanding guest. No native renderer call, image assets or PS3 SDK.
typedef unsigned u32;
typedef unsigned long addr;
extern u32 sysmodule_load(u32);
extern u32 gcm_init(u32*,u32,u32,u32);
extern u32 gcm_flip_mode(u32),gcm_display(u32,u32,u32,u32,u32);
extern addr gcm_control(void);
extern u32 gcm_flip_handler(const u32*),gcm_config(u32*);
extern const u32 flip_descriptor[];
#ifdef NOVA_TEST_PAD_SCENE
extern u32 pad_init(u32),pad_data(u32,u32*),pad_end(void);
#endif
#if defined(NOVA_TEST_PACED) || defined(NOVA_OPEN_DEMO)
extern u32 wait_for_vblank_poll(void);
#ifdef NOVA_OPEN_DEMO
enum { game_steps=600, displays=2, flip_mode=2 }; // about 20 seconds, or Start
#else
enum { game_steps=180, displays=2, flip_mode=2 };
#endif
#else
enum { game_steps=3, displays=1, flip_mode=1 };
#endif
volatile u32 flip_count;
static const u32 xs[3][3]={
    {0xbf600000,0xbe000000,0xbf000000}, // -0.875, -0.125, -0.5
    {0x3e000000,0x3f600000,0x3f000000}, // +0.125, +0.875, +0.5
    {0xbec00000,0x3ec00000,0}           // -0.375, +0.375,  0
};
static const u32 colors[3]={0xffff0000,0xff00ff00,0xff0000ff};
static const u32 centers[3]={32,96,64};
static const u32 fp[8]={(1u<<24)|(15u<<9)|1,(7u<<18)|(0xe4u<<9)|2,0,0,0,0,0,0x3f800000};
static u32 swap_halves(u32 x){return (x>>16)|(x<<16);}
#define WORD(x) do { fifo[end++]=(x); } while(0)
#define HEAD(id,n) WORD(((u32)(n)<<18)|(id))
#define ONE(id,a) do {HEAD(id,1);WORD(a);} while(0)
unsigned nova_scene(unsigned seed) {
    const u32 bg=0xff102030,io=0x100000,pitch=512;
    volatile u32* const fifo=(volatile u32*)(addr)io;
    volatile u32* const vertices=(volatile u32*)(addr)(io+0xe000);
    u32 desc=0,config[6],end=0;
    if(sysmodule_load(0x10)||gcm_init(&desc,65536,io,io)||gcm_flip_mode(flip_mode)||
       gcm_display(0,0,pitch,128,72)||gcm_flip_handler(flip_descriptor)||gcm_config(config)) return 10;
    volatile u32* const control=(volatile u32*)gcm_control();
    volatile u32* const local=(volatile u32*)(addr)config[0];
    volatile u32* const fragment=(volatile u32*)(addr)(config[0]+0x20000);
    for(u32 i=0;i<8;i++) fragment[i]=swap_halves(fp[i]);
    const u32 src=(0x1b<<8)|2;
    HEAD(0xb80,4);WORD((1u<<30)|(63<<15));WORD((1u<<22)|(src>>9));WORD((src&511)<<23);WORD((15u<<13)|1);
    ONE(0x8e4,0x20001);ONE(0x1d60,0x40);
    HEAD(0x200,5);WORD(128u<<16);WORD(72u<<16);WORD(0x108);WORD(pitch);WORD(0);
    ONE(0x220,1);ONE(0x324,0x01010101);HEAD(0x8c0,2);WORD(128u<<16);WORD(72u<<16);
    HEAD(0xa20,2);WORD(0x42800000);WORD(0x42100000);
    HEAD(0xa30,3);WORD(0x42800000);WORD(0x42100000);WORD(0x3f800000);
    ONE(0x1680,0x8000e000);ONE(0x1740,0x1042);
#ifdef NOVA_TEST_PAD_SCENE
    u32 pad[11],buttons=0,slot=1,observed_path=0; // left, centre, right
    if(sysmodule_load(0x17)||pad_init(1)) return 11;
#endif
#ifdef NOVA_TEST_PACED
    u32 previous=3, changes=0;
#endif
    for(u32 frame=0;frame<game_steps;frame++) {
#ifdef NOVA_TEST_PAD_SCENE
        const u32 status=pad_data(0,pad);
#ifdef NOVA_OPEN_DEMO
        if(status==0x80121107u) buttons=0; // No device yet; stay visible, poll again.
        else
#endif
        {
            if(status) return 12;
            if(pad[0]==8) buttons=pad[2]>>16;
            else if(pad[0]!=0) return 13;
        }
#ifdef NOVA_OPEN_DEMO
        if(buttons&8) return pad_end()?14:42;
#endif
        const u32 horizontal=buttons&0xa0;
        if(horizontal==0x80 && slot>0) slot--;
        if(horizontal==0x20 && slot<2) slot++;
        const u32 id=slot==0?0:slot==2?1:2;
#else
        const u32 id=(seed+frame)%3;
#endif
        // Negative control: submit new colors but keep the old vertex positions.
#ifdef NOVA_TEST_HOLD_GEOMETRY
        const u32 geometry=seed%3;
#else
        const u32 geometry=id;
#endif
        for(u32 v=0;v<3;v++) {
            vertices[v*4]=xs[geometry][v];
            vertices[v*4+1]=v==2?0x3f400000:0xbf400000;
            vertices[v*4+2]=0;vertices[v*4+3]=0x3f800000;
        }
        for(u32 channel=0;channel<3;channel++) fragment[4+channel]=id==channel?0x3f80:0;
        ONE(0x1d90,bg);ONE(0x1d94,0xf0);ONE(0x1808,5);ONE(0x1814,0x02000000);ONE(0x1808,0);
        for(u32 repeat=0;repeat<displays;repeat++) {
            ONE(0xe920,0); // No intervening draw on the repeat flip.
            control[0]=end*4;
            for(u32 spin=0;flip_count!=frame*displays+repeat+1;spin++) {
#if defined(NOVA_TEST_PACED) || defined(NOVA_OPEN_DEMO)
                if(spin>750 || wait_for_vblank_poll()) return 15;
#else
                if(spin>50000) return 15;
#endif
            }
            if(local[0]!=bg) return 16;
            for(u32 probe=0;probe<3;probe++) {
                const u32 pixel=local[36*128+centers[probe]];
                if(pixel!=(probe==id?colors[id]:bg)) {
#ifdef NOVA_TEST_PACED
                    return 77; // Never collide with success on a long run.
#else
                    return 20+frame*3+probe;
#endif
                }
#ifdef NOVA_TEST_PACED
                if(pixel!=bg) {
                    if(previous!=3) {
                        if((previous!=probe)!=(repeat==0)) return 75;
                        if(previous!=probe) changes++;
                    }
                    previous=probe;
                }
#elif defined(NOVA_TEST_PAD_SCENE) && !defined(NOVA_OPEN_DEMO)
                // Encode the position observed in guest video memory, not the input.
                if(pixel!=bg) observed_path=observed_path*3+probe;
#endif
            }
        }
    }
#ifdef NOVA_TEST_PAD_SCENE
    if(pad_end()) return 14;
#ifdef NOVA_TEST_PACED
    return changes==game_steps-1 ? 42 : 76;
#elif defined(NOVA_OPEN_DEMO)
    return 42;
#else
    return 100+observed_path;
#endif
#else
    return 42;
#endif
}
