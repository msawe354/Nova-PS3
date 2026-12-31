// Static open-guest import records in the format used by the existing open RSX fixture.
.abiversion 2
.section .text.start,"ax"
.globl _start
_start:
    lis 1,stack_top@ha
    addi 1,1,stack_top@l
    lis 2,.TOC.@ha
    addi 2,2,.TOC.@l
#ifdef NOVA_TEST_PAD_SCENE
    // A concrete ELFv2 caller may keep a live value at +40. Call an HLE
    // handler before initialization (no report consumed) and check it survives.
    lis 8,0x1357
    ori 8,8,0x2468
    std 8,40(1)
    li 3,0
    li 4,0
    bl pad_data
    ld 9,40(1)
    lis 8,0x1357
    ori 8,8,0x2468
    cmpd 8,9
    beq .Lbridge_ok
    li 3,74
    li 11,3
    sc
.Lbridge_ok:
#endif
    li 3,NOVA_SEED
    bl nova_scene
    li 11,3
    sc
    trap
#if defined(NOVA_TEST_PACED) || defined(NOVA_OPEN_DEMO) || defined(NOVA_TEST_POLLED_FLIP)
.globl wait_for_vblank_poll
wait_for_vblank_poll:
    li 3,4000
    li 11,141
    sc
    blr
#endif
on_flip:
    lis 8,flip_count@ha
    lwz 9,flip_count@l(8)
    addi 9,9,1
    stw 9,flip_count@l(8)
    blr
.macro entry name
    .globl \name
\name:
    // Bridge the compiler's ELFv2 C frame to NOVA's PS3 linkage area.
    // Direct guest imports save TOC at sp+40; don't overwrite a caller spill.
    stdu 1,-64(1)
    mflr 0
    std 0,16(1)
    bl \name\()_guest_import
    ld 0,16(1)
    mtlr 0
    addi 1,1,64
    blr
\name\()_guest_import:
    blr
.endm
entry sysmodule_load
entry gcm_init
entry gcm_flip_mode
entry gcm_display
entry gcm_control
entry gcm_flip_handler
entry gcm_config
#ifdef NOVA_TEST_POLLED_FLIP
entry gcm_flip_reset
entry gcm_flip_status
entry gcm_flip_submit
entry gcm_flip_wait
#endif
#ifdef NOVA_TEST_PAD_SCENE
entry pad_init
entry pad_data
entry pad_end
#endif
.section .rodata,"a"
sysname: .asciz "cellSysmodule"
gcmname: .asciz "cellGcmSys"
#ifdef NOVA_TEST_PAD_SCENE
padname: .asciz "sys_io"
.balign 4
padids: .long 0x1cf98800,0x8b72cda1,0x4d9b75d5
padstubs: .long pad_init_guest_import,pad_data_guest_import,pad_end_guest_import
#endif
.balign 4
sysids: .long 0x32267a31
sysstubs: .long sysmodule_load_guest_import
gcmids: .long 0x15bae46b,0x4ae8d215,0xa53d12ae,0xa547adde,0xa41ef7e8,0xe315a0b2
#ifdef NOVA_TEST_POLLED_FLIP
.long 0xb2e761d4,0x72a577ce,0xdc09357e,0x983fb9aa
#endif
gcmstubs: .long gcm_init_guest_import,gcm_flip_mode_guest_import,gcm_display_guest_import,gcm_control_guest_import,gcm_flip_handler_guest_import,gcm_config_guest_import
#ifdef NOVA_TEST_POLLED_FLIP
.long gcm_flip_reset_guest_import,gcm_flip_status_guest_import,gcm_flip_submit_guest_import,gcm_flip_wait_guest_import
#endif
.globl flip_descriptor
flip_descriptor: .long on_flip,0
imports:
.long 0x2c000001,1,0,0,sysname,sysids,sysstubs,0,0,0,0
#ifdef NOVA_TEST_POLLED_FLIP
.long 0x2c000001,10,0,0,gcmname,gcmids,gcmstubs,0,0,0,0
#else
.long 0x2c000001,6,0,0,gcmname,gcmids,gcmstubs,0,0,0,0
#endif
#ifdef NOVA_TEST_PAD_SCENE
.long 0x2c000001,3,0,0,padname,padids,padstubs,0,0,0,0
#endif
end_imports:
.section .params,"a"
.long 32,0x1b434cec,0,0,0,0,imports,end_imports
