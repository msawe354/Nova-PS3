# SPU extended single arithmetic

FA, FS and FM operate on four extended-range singles: exponent 255 is
finite, exponent-zero inputs are zero, a zero result is positive, and
precision is truncated toward zero. Overflow saturates to the signed
largest representable value and underflow flushes to zero. Per-lane
OVF/UNF/DIFF status is sticky in FPSCR. An input with the maximum
exponent or a denormal input can set DIFF even when the result is zero.
The implementation does not change the host floating-point environment.

A 24-by-24-bit product fits in 48 exact bits. Addition/subtraction with
nearby exponents aligns the two integer significands exactly. With larger
gaps, a nonzero opposite-sign operand changes truncation to the preceding
representable magnitude; even the tiniest positive addend can overflow
Smax before rounding. The test uses a different model: integer coefficients
in 560 binary columns, carry/borrow propagation, then direct extraction of
result bits and flags. It covers near-cancellation, extended values, scaled
subnormals and source/destination aliases, followed by a guest arithmetic
chain returning 42. No guest application speed or frame rate is implied.

Source: IBM [SPU ISA v1.2](https://moss.csc.ncsu.edu/~mueller/cluster/ps3/SDK3.0/docs/arch/SPU_ISA_v1.2_27Jan2007_pub.pdf),
§§9.1/9.3, FA/FS/FM definitions on pp. 202, 204 and 206.
