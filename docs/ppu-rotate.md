# PPU rotate masks in 64-bit mode

The word operations `rlwimi`, `rlwinm`, and `rlwnm` use a replicated
source low word and a **64-bit** mask. When MB exceeds ME, the generated
mask wraps through bits 63 and 0. The upper half of the result then
comes from the rotated word, even in the insert form. When the mask
does not wrap, the upper half remains unchanged for insert and zero for
the other two instructions.

The MDS-format `rldcl` / `rldcr` instructions take their rotation
count from the low six bits of RB, including counts 32–63. They use the
same split mask endpoint field as the immediate forms, but a different
XO encoding. Rc records the final **64-bit** value in CR0.

Source: IBM [PowerPC User Instruction Set Architecture, Book I,
v2.02](https://powerpc.dev/general/PPC_Vers202_Book1_public.pdf),
section 3.3.12.1. The `ppu_rotate` test constructs its own guest instructions
and checks each output bit using source-bit indices rather than host rotate
functions. It checks wraparound, high-register bits, source overlap, and
both Rc values. It needs no game or firmware.
