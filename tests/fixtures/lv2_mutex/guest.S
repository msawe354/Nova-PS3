// Original freestanding ELF; parent/worker exercise the real LV2 ownership/wait path.
.abiversion 2
.macro addr r,sym
    lis \r,\sym@ha
    addi \r,\r,\sym@l
.endm
.macro load_id sym
    addr 8,\sym
    lwz 3,0(8)
.endm
.macro syscall n
    li 11,\n
    sc
.endm
.macro success n
    syscall \n
    cmpwi 3,0
    bne fail
.endm
.macro expect n,low
    syscall \n
    lis 9,0x8001
    ori 9,9,\low
    cmpw 3,9
    bne fail
.endm
.section .text.start,"ax"
.globl _start
_start:
    addr 1,stack_top
    addr 3,mid
    addr 4,mattr
    success 100
    load_id mid
    success 103
    load_id mid
    expect 103,8
    load_id mid
    li 4,0
    expect 102,8
    load_id mid
    expect 101,10
    load_id mid
    success 104
    load_id mid
    success 101
    load_id mid
    expect 103,5

    addr 8,mattr
    li 9,16
    stw 9,4(8)
    addr 3,mid
    addr 4,mattr
    success 100
    load_id mid
    li 4,0
    success 102
    load_id mid
    success 103
    addr 3,sid
    addr 4,sattr
    li 5,0
    li 6,1
    success 90
    addr 3,tid
    addr 4,worker_desc
    li 5,0
    li 6,500
    lis 7,1
    li 8,1
    li 9,0
    bl create_thread
    cmpwi 3,0
    bne fail
    load_id sid
    li 4,0
    success 92
    success 43 // worker has completed the timed wait, give it the next lock attempt
    load_id mid
    success 104 // first recursive level, ownership must not transfer
    addr 8,marker
    lwz 9,0(8)
    cmpwi 9,1
    bne fail
    load_id mid
    success 104
    addr 8,tid
    lwz 3,4(8)
    addr 4,joined
    success 44
    addr 8,joined
    lwz 9,4(8)
    cmpwi 9,57
    bne fail
    addr 8,marker
    lwz 9,0(8)
    cmpwi 9,2
    bne fail
    load_id mid
    success 101
    load_id sid
    success 91
    li 3,42
    syscall 3
fail:
    li 3,19
    syscall 3
worker:
    load_id mid
    expect 103,10
    load_id mid
    expect 104,9
    load_id mid
    li 4,1500
    expect 102,11
    addr 8,marker
    li 9,1
    stw 9,0(8)
    load_id sid
    li 4,1
    success 94
    load_id mid
    li 4,0
    success 102
    addr 8,marker
    li 9,2
    stw 9,0(8)
    load_id mid
    success 104
    li 3,57
    syscall 41
    trap
create_thread: blr
.section .rodata,"a"
name: .asciz "sysPrxForUser"
.balign 4
nid: .long 0x24a1ea07
stub: .long create_thread
imports: .long 0x2c000001,1,0,0,name,nid,stub,0,0,0,0
end_imports:
worker_desc: .long worker,0
.section .params,"a"
.long 32,0x1b434cec,0,0,0,0,imports,end_imports
.section .data,"aw"
.balign 8
mattr: .long 2,0x20,0x200,0x2000,0,0,0,0,0,0
sattr: .long 2,0x200,0,0,0,0,0,0
mid: .long 0
sid: .long 0
tid: .quad 0
joined: .quad 0
marker: .long 0
