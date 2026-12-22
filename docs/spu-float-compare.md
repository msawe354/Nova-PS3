# Extended-single SPU comparisons

The SPU's four required word-lane comparisons (FCEQ, FCMEQ, FCGT, FCMGT)
always use its extended-range single format. An exponent of zero means
zero for either sign and every fraction. An exponent of 255 is finite:
interpreting the operand as a host IEEE binary32 NaN or infinity would
give wrong predicates. Comparisons produce an all-ones or all-zeros
mask independently for every lane, without changing the FPSCR.

Reference: IBM [Synergistic Processor Unit ISA v1.2](
https://arcb.csc.ncsu.edu/~mueller/cluster/ps3/SDK3.0/docs/arch/SPU_ISA_v1.2_27Jan2007_pub.pdf),
section 9.1 and pages 231–234. The `spu_float_compare` differential
test decodes the significand and exponent into binary64, which represents
every SPU single input exactly. It checks boundary and reproducible
generated vectors, source/destination aliasing and an SPU branch
on an extended-range result. It does not implement or test the other
arithmetic or double-precision instructions.
