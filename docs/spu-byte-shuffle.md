# SPU byte shuffle

SHUFB selects each output byte from 32 big-endian input bytes or one of
three immediate byte constants. All operands are read before a potentially
aliased destination is updated. On x86 with GCC/Clang, a runtime SSSE3
feature check selects a two-source PSHUFB path; hosts without that feature
or dispatch support retain a portable scalar implementation. No global
compiler flag changes the emulator's minimum CPU requirements.

The differential test sweeps all 256 control values in each lane, source
overlap and four destination aliases (8,192 guest vectors). It checks both
the interpreter and the scalar fallback against an independent unpacked
byte table. Semantics: IBM [SPU ISA v1.2, Shuffle Bytes, p. 116](
https://moss.csc.ncsu.edu/~mueller/cluster/ps3/SDK3.0/docs/arch/SPU_ISA_v1.2_27Jan2007_pub.pdf#page=116).

With `-DNOVA_BENCHMARKS=ON`, `bench_spu_shuffle` interprets 524,288
SHUFB instructions plus loop control and verifies every live result
against an untimed scalar model. GCC 14.2 Release on a shared AMD EPYC
9V45: across nine alternating A/B pairs against cca72f2, median of
seven-run medians was 19.92 ms before and 6.69 ms after (2.98x).
The optimized version won all nine pairs. Timings varied with host load;
these are measurements of this generated guest, not application frame rates.
