// Freestanding ELFv2 homebrew. A dedicated linkage area isolates PS3 imports
// from any compiler temporaries in the ELFv2 caller's frame.
.abiversion 2
.section .text.start,"ax"
.globl _start
_start:
    lis 1,stack_top@ha
    addi 1,1,stack_top@l
    lis 2,.TOC.@ha
    addi 2,2,.TOC.@l
    bl startup
    li 11,3
    sc
    trap
.macro callgate name
    .globl \name
\name:
    stdu 1,-64(1)
    mflr 0
    std 0,16(1)
    bl \name\()_import
    ld 0,16(1)
    mtlr 0
    addi 1,1,64
    blr
\name\()_import:
    blr
.endm
callgate load_module
callgate boot_check
callgate permit
callgate get_int
callgate get_text
.section .rodata,"a"
sys: .asciz "cellSysmodule"
game: .asciz "cellGame"
.balign 4
sys_ids: .long 0x32267a31
sys_entries: .long load_module_import
game_ids: .long 0xf52639ea,0x70acec67,0xb7a45caf,0x3a5d726a
game_entries: .long boot_check_import,permit_import,get_int_import,get_text_import
imports:
.long 0x2c000001,1,0,0,sys,sys_ids,sys_entries,0,0,0,0
.long 0x2c000001,4,0,0,game,game_ids,game_entries,0,0,0,0
imports_end:
.section .params,"a"
.long 32,0x1b434cec,0,0,0,0,imports,imports_end
