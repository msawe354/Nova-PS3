# SPU local-store transfers

Guest instruction fetches and word reads use a single bounds check and
a copy into a native word, then adjust lane endianness. Quadword loads
and stores likewise check/copy 16 bytes at a time; they preserve the
existing effective-address masking, big-endian byte order inside each
32-bit lane, and visibility of newly written instructions. Host pointers
do not need to be aligned. MFC command processing is unchanged.

The `spu_local_quads` test executes D, X, absolute and PC-relative
load/store forms, including the first and last aligned local-store
quadwords, wrapped addresses, byte checks and execution after a store.
The addressing forms follow IBM [SPU ISA v1.2, Load and Store Instructions](
https://arcb.csc.ncsu.edu/~mueller/cluster/ps3/SDK3.0/docs/arch/SPU_ISA_v1.2_27Jan2007_pub.pdf).

Configure with `-DNOVA_BENCHMARKS=ON` and run `bench_spu_local` for
a generated 688,129-instruction SPU loop updating a 64 KiB local buffer.
The benchmark checks all 16,384 words after each sample. It measures a
local-store workload, not game frame rate or cross-processor DMA bandwidth.
