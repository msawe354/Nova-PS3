# PPU fixed-point exception register

In 64-bit mode, the add, subtract-from, and negate XO families implement
optional overflow reporting (OE) and optional CR0 recording (Rc). For OE=1
the operation writes OV for the full result (including carry-in) and sets
SO on overflow. A non-overflow result never clears SO. CR0 reflects the new
SO, not its previous value. Only the carrying and extended forms write CA.
The mtxer/mfxer SPR aliases write/read SO, OV, CA and the seven-bit string
byte count in guest thread state; reserved bits read as zero.

Reference: IBM [PowerPC User Instruction Set Architecture, Book I,
v2.02](https://powerpc.dev/general/PPC_Vers202_Book1_public.pdf),
sections 3.2.2 (XER), 3.3.8 (arithmetic), and 3.3.13 (SPR transfers).
The `ppu_xer` test executes original instruction words over boundary
operands, prior flags, all OE/Rc settings, and destination overlap with
either input. Its reference adds one bit at a time, independently of
the host full-width implementation. This test measures correctness, not
game compatibility or frame rate.
