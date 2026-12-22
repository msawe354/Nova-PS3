// Original freestanding two-buffer guest. Do not substitute an immediate flip or CPU callback for the wait.
typedef unsigned u32;
typedef unsigned long addr;
extern u32 sysmodule_load(u32),gcm_init(u32*,u32,u32,u32),gcm_flip_mode(u32);
extern u32 gcm_display(u32,u32,u32,u32,u32),gcm_config(u32*);
extern addr gcm_control(void);
extern void wait_for_vblank_poll(void);
extern u32 gcm_flip_status(void),gcm_flip_submit(volatile u32*,u32);
extern void gcm_flip_reset(void),gcm_flip_wait(volatile u32*);
volatile u32 flip_count; // unused start.S callback
unsigned nova_scene(unsigned _) {
    (void)_;
    const u32 io=0x100000,width=4,height=2;
    u32 desc=0,config[6];
    if(sysmodule_load(0x10)||gcm_init(&desc,65536,io,io)||gcm_flip_mode(2)||gcm_config(config)) return 10;
    if(gcm_display(0,0,16,width,height)||gcm_display(1,64,16,width,height)) return 11;
    volatile u32 *ctx=(volatile u32*)(addr)desc,*ctrl=(volatile u32*)gcm_control();
    volatile u32 *local=(volatile u32*)(addr)config[0];
    for(u32 id=0;id<2;id++) for(u32 i=0;i<8;i++)
        local[id*16+i]=0xfd102030u+((id?25u:3u)*i<<16)+id*0x000b00;
    for(u32 id=0;id<2;id++) {
        gcm_flip_reset();
        if(!gcm_flip_status()) return 21;
        if(gcm_flip_submit(ctx,id)) return 22;
        ctrl[0]=ctx[2]-io; // publish the flip, just as rsxFlushBuffer does
        gcm_flip_wait(ctx);
        volatile u32 *tail=(volatile u32*)(addr)ctx[2];
        tail[0]=0x40050;tail[1]=100+id;ctx[2]+=8; // reference write AFTER the GPU wait
        ctrl[0]=ctx[2]-io;
        for(u32 spin=0;gcm_flip_status();spin++) {if(spin>100) return 23;wait_for_vblank_poll();}
        for(u32 spin=0;ctrl[2]!=100+id;spin++) {if(spin>100) return 24;wait_for_vblank_poll();}
        if(gcm_flip_status()) return 25;
    }
    return 42;
}
