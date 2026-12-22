# Native PPU constant construction

The x86-64 JIT accepts ori/oris/xori/xoris and the non-record immediate
shift aliases sldi (rldicr) and srdi (rldicl). This keeps a common 64-bit
constant build (lis; ori; sldi; oris; ori) in one block. Other rotate
masks and Rc forms still stop compilation and go to the interpreter.
An immediate with bit 31 set must not set or invert the high half of the
guest GPR: OR/XOR r64,imm32 sign-extends on x86-64, so these masks use a
volatile scratch register with a zero-extended 32-bit load instead.

* Guest encodings: IBM [PowerPC User Instruction Set Architecture, Book I,
  v2.02](https://powerpc.dev/general/PPC_Vers202_Book1_public.pdf),
  sections 3.3.11 and 3.3.12.
* Host encodings: AMD [AMD64 Architecture Programmer's Manual, volume
  3](https://docs.amd.com/api/khub/documents/j44LvPXzuuXgM0WyHKQfeQ/content), logical
  instructions and SAL/SHL/SHR.

The `ppu_jit_constants` test checks each shift count and register aliasing
against both the interpreter and explicitly computed constants. Supported
hosts must run the complete hot loop natively; a record form must stop
before it would change CR0. Unsupported hosts can run the interpreter
checks only. The optional `bench_jit_constants` target (configure with
`-DNOVA_BENCHMARKS=ON`) times 900,000 synthetic instructions in 126-step
quanta. This is not a game or a frame-rate benchmark.
