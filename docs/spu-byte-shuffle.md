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

## Whole-quadword byte motion

ROTQBY, ROTQMBY and SHLQBY each have register, immediate and bit-count
forms. The register bit-count selects the relevant byte-count bits before
negation for a right shift; the rotate wraps at 16, whereas either shift
zeros out when its magnitude is 16 or more. See IBM ISA v1.2 pp. 124–126,
131–133 and 140–142, linked above. The x86 SSSE3 path performs one
byte shuffle using a bounded selector table. The portable path shifts
four explicit big-endian word lanes and never shifts a word by 32.

The differential test enumerates all 7-bit immediates, all relevant
register bits and irrelevant high bits, source/destination aliases,
and register-count/source overlap: 7,680 guest instructions, also
checking the fallback against a byte-at-a-time serial oracle.

`bench_spu_byte_motion` runs a 128-operation mixed guest loop 4,096
times and checks all eight live output registers outside timing. On the
shared AMD EPYC 9V45, GCC 14.2 Release, nine interleaved pairs against
450780f gave median-of-seven-run medians of 11.59 ms before, 4.61 ms
after (2.51x; faster in 9/9). This measures the guest loop, not rendering
or an application's FPS.
