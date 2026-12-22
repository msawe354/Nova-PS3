# SPU scaled float-to-integer conversion

CFLTS and CFLTU convert four extended-range single values to signed or
unsigned 32-bit integers after power-of-two scaling. They truncate toward
zero and saturate instead of wrapping. The immediate contains 173 minus
the scale, and legal scales range from 0 to 127 inclusive. NOVA chooses
a zero result for architecturally undefined scale encodings. An exponent
of 255 in an SPU operand is a finite normal, not a host NaN or infinity.

Reference: IBM [Synergistic Processor Unit ISA v1.2](
https://arcb.csc.ncsu.edu/~mueller/cluster/ps3/SDK3.0/docs/arch/SPU_ISA_v1.2_27Jan2007_pub.pdf),
section 9.1 and the instruction definitions on pp. 221 and 223. The `spu_float_to_fixed` test
uses binary64 as an exact reference for decoding and power-of-two
scaling; the interpreter instead shifts the integer significand. The
test covers every legal scale, exponent, sign, source/destination
aliasing, clipping boundaries and the result in a guest mailbox. General SPU arithmetic is separate.

## Integer to extended single

CSFLT and CUFLT convert signed/unsigned integers, then divide by a power
of two (155 minus I8; legal scale 0–127). NOVA normalizes unsigned magnitude
and truncates the significand in integer arithmetic. No legal input can
overflow. Nonzero magnitudes below the minimum normal return **positive**
zero and set sticky UNF and DIFF only in the affected slice; truncating
an otherwise normal result does not by itself set DIFF. Undefined scale
encodings return zero without setting flags. FSCRWR updates only defined
FPSCR bits (not its false target); FSCRRD returns zeros in unused positions.
See ISA §§9.1, 9.3 and instruction descriptions pp. 220, 222, 235–236.

The separate differential test uses exact binary64 power-of-two scaling,
host float conversion corrected toward zero, and register/flag comparisons
for 1,048,576 lanes across all legal scales. It also runs a dependent
CSFLT/CFLTS chain that delivers 42 to the guest mailbox.
