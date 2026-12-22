// Direct ELFv2 entry; call our C function with an original seed and exit via LV2.
.abiversion 2
.section .text.start,"ax"
.globl _start
_start:
    lis 1, stack_top@ha
    addi 1,1,stack_top@l
    li 3, NOVA_SEED
    bl nova_simulate
    li 11,3
    sc
    trap
