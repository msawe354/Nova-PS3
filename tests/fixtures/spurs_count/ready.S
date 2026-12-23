// Original freestanding open PPC64 guest. Every workload object is initialized by guest imports.
.abiversion 2
.macro addr r,sym
    lis \r,\sym@ha
    addi \r,\r,\sym@l
.endm
.macro call_ok target
    bl \target
    cmpwi 3,0
    bne fail
.endm
.macro args
    addr 3,group
    addr 8,wid
    lwz 4,0(8)
    addr 5,old
.endm
.macro old_is val
    addr 8,old
    lwz 9,0(8)
    cmpwi 9,\val
    bne fail
.endm
.section .text.start,"ax"
.globl _start
_start:
    addr 1,stack_top
    li 3,10
    call_ok sys_load
    addr 3,spurs_attr
    li 4,1
    li 5,0
    li 6,1
    li 7,100
    li 8,1001
    li 9,1
    call_ok spurs_attr_init
    addr 3,group
    addr 4,spurs_attr
    call_ok spurs_init
    addr 3,job_attr
    li 4,1
    li 5,0
    addr 6,policy
    li 7,16
    li 8,0
    addr 9,priorities
    li 10,1
    stw 10,116(1)
    call_ok job_attr_init
    addr 3,group
    addr 4,wid
    addr 5,job_attr
    call_ok add_work
    args
    li 6,17
    call_ok swap
    old_is 0
    args
    li 6,-20
    call_ok add_count
    old_is 17
    args
    li 6,1
    li 7,9
    call_ok cas
    old_is 0
    args
    li 6,0
    li 7,4
    call_ok cas
    old_is 0
    args
    li 6,0
    call_ok swap
    old_is 4
    li 3,42
    b finish
fail:
    li 3,19
finish:
    li 11,3
    sc
    trap
sys_load: blr
spurs_attr_init: blr
spurs_init: blr
job_attr_init: blr
add_work: blr
swap: blr
add_count: blr
cas: blr
.section .rodata,"a"
namesys: .asciz "cellSysmodule"
namespurs: .asciz "cellSpurs"
.balign 4
sysids: .long 0x32267a31
sysstubs: .long sys_load
spids: .long 0x95180230,0xaa6269a8,0xefeb2679,0xc0158d8b,0x49a3426d,0x75211196,0xf1d3552d
spstubs: .long spurs_attr_init,spurs_init,job_attr_init,add_work,swap,add_count,cas
imports:
.long 0x2c000001,1,0,0,namesys,sysids,sysstubs,0,0,0,0
.long 0x2c000001,7,0,0,namespurs,spids,spstubs,0,0,0,0
end_imports:
.section .params,"a"
.long 32,0x1b434cec,0,0,0,0,imports,end_imports
.section .data,"aw"
.balign 16
policy: .long 0,0,0,0
priorities: .long 0,0 // no SPU takes permits during guest readback
.section .bss,"aw",@nobits
.balign 128
group: .space 4096
spurs_attr: .space 512
job_attr: .space 512
wid: .space 4
old: .space 4
