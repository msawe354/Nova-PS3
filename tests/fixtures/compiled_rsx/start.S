// Static open-guest import records in the format used by the existing open RSX fixture.
.abiversion 2
.section .text.start,"ax"
.globl _start
_start:
    lis 1,stack_top@ha
    addi 1,1,stack_top@l
    lis 2,.TOC.@ha
    addi 2,2,.TOC.@l
    li 3,NOVA_SEED
    bl nova_scene
    li 11,3
    sc
    trap
on_flip:
    lis 8,flip_count@ha
    lwz 9,flip_count@l(8)
    addi 9,9,1
    stw 9,flip_count@l(8)
    blr
.macro entry name
    .globl \name
\name:
    blr
.endm
entry sysmodule_load
entry gcm_init
entry gcm_flip_mode
entry gcm_display
entry gcm_control
entry gcm_flip_handler
entry gcm_config
.section .rodata,"a"
sysname: .asciz "cellSysmodule"
gcmname: .asciz "cellGcmSys"
.balign 4
sysids: .long 0x32267a31
sysstubs: .long sysmodule_load
gcmids: .long 0x15bae46b,0x4ae8d215,0xa53d12ae,0xa547adde,0xa41ef7e8,0xe315a0b2
gcmstubs: .long gcm_init,gcm_flip_mode,gcm_display,gcm_control,gcm_flip_handler,gcm_config
.globl flip_descriptor
flip_descriptor: .long on_flip,0
imports:
.long 0x2c000001,1,0,0,sysname,sysids,sysstubs,0,0,0,0
.long 0x2c000001,6,0,0,gcmname,gcmids,gcmstubs,0,0,0,0
end_imports:
.section .params,"a"
.long 32,0x1b434cec,0,0,0,0,imports,end_imports
