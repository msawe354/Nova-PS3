# Fragment LG2 / EX2 and open fog shaders

LG2 (0x1d) and EX2 (0x1c) read the first swizzled scalar component and
replicate the result. The fragment translator uses the shared scalar
approximation builder, including classification of zero, infinity and NaN.
The cached program, write masks, destination precision and texture selection
retain their normal behavior.

Public reference: [PSL1GHT fragment encoding](https://github.com/ps3dev/PSL1GHT/blob/master/common/librsxcgc/common/rsx_fp_ucode.h)
and [NV_fragment_program sections 3.11.5.8 and 3.11.5.12](https://registry.khronos.org/OpenGL/extensions/NV/NV_fragment_program.txt).

## Reproducible checks without third-party assets

`rsx_texture_reuse_tests --fp-exp-log` checks finite results against
outward-rounded numerical bounds before UNORM conversion, and exceptional
results via comparisons inside the shader. A non-replicated result fails the
four-channel readback.

`ctest -R compiled_fragment_depth` builds original PPC64 ELF guests. One
variant sets a changing clip W and computes a nonlinear fog factor with LG2,
MUL and EX2. The four channels in guest VRAM are checked against a small
integer reference table; a separate host-side oracle computes the expected
display gradient with exponentiation and checks every captured pixel. Across
the RCP, MOV negative-control and nonlinear variants this covers six launches
(interpreter and JIT) and 192 captured pixels. None of the guests upload a
precomputed display image.

## Additional local ClassiCube observation

A separate measurement used the public PS3 ELF with build hash prefix
`4df56be0` and the equivalent [open ClassiCube PS3 shader sources](https://github.com/ClassiCube/ClassiCube/tree/master/misc/ps3).
The ClassiCube executable was **not booted**. Only named, embedded vertex and
fragment program data were read; no third-party code or shader assets are
shipped with this test.

The six fragment shaders all translated (four before LG2/EX2). For an
independent raster check we loaded the three original vertex programs and six
original fragment programs, populated the embedded fog uniform through its
offset tables, and submitted all nine applicable coloured, textured and
texture-offset pairs through guest RSX FIFO. An original 8x4 test triangle
with varying clip W, a projection matrix and a striped texture distinguished
the vertex transformations and the two kinds of fog. In each run
the host calculated expected RGBA8 from the published high-level shader
formulas, not from a captured reference image. All 1,152 channels were within
one UNORM8 step on lavapipe; all six pairs without linear fog were exact.
The three linear-fog pairs differed by at most one step. This is evidence about
those programs on this test geometry, not a claim about game startup, the
game's own frames, or performance.
