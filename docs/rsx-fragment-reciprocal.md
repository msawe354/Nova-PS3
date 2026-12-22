# Fragment RCP and projective depth

Fragment RCP (opcode 0x1a) reciprocates the first component after swizzling
and source modifiers, broadcasts it to all result lanes, then applies the
normal result scale, precision and write mask. It reuses the existing
unclamped reciprocal implementation (not RCC): signed zero maps to signed
infinity, signed infinity to signed zero, and NaN to NaN.

The [open ClassiCube PS3 graphics code](https://github.com/ClassiCube/ClassiCube/blob/master/src/ps3/Graphics_PS3.c)
loads six fragment shader programs. A local, read-only translation of those
six original programs (not guest execution) gave the following:

| Program variant | Before fragment RCP | After fragment RCP |
| --- | --- | --- |
| Coloured/textured, no fog | Translated | Translated |
| Coloured/textured, linear fog | Rejected opcode 26 | Translated |
| Coloured/textured, exponential fog | Rejected opcode 26 | Rejected opcode 29 |

This comparison does not demonstrate initialization, end-to-end game rendering,
playability or frame rate. No third-party shader binary is included.

The independent `rsx_texture_reuse_tests --rcp` checks finite and exceptional
reciprocals in the fragment program before conversion to a colour. It also
checks the clip-depth gradient recovered from the reciprocal W supplied by
rasterization. `compiled_fragment_depth` compiles an original PPC64 ELF and
runs it through the normal CLI with interpreter and JIT. Both runs independently
verify 32 VRAM pixels from the guest and 32 display pixels from the captured
scanout. Replacing RCP by MOV makes the guest return the deliberate failure
code, and the independent host check verifies the *different* gradient.

Sources: [PSL1GHT fragment opcodes](https://github.com/ps3dev/PSL1GHT/blob/master/common/librsxcgc/common/rsx_fp_ucode.h)
and [NV_fragment_program sections on WPOS and RCP](https://registry.khronos.org/OpenGL/extensions/NV/NV_fragment_program.txt).
