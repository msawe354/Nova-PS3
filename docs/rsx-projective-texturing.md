# Fragment TXP: 2D projective texture lookup

The guest fragment opcode 0x18 samples the existing 2D texture binding with
coordinates (source.x/source.w, source.y/source.w), after applying the source
swizzle and modifiers. Texture state, sampler allocation and color writeback
are shared with TEX. The renderer translates xyw to a three-component SPIR-V
coordinate for OpImageSampleProjImplicitLod; TEX retains its two-component xy
coordinate and OpImageSampleImplicitLod. Explicit LOD, cube maps, arrays and
depth comparisons are not implemented by this change.

The original open FIFO test in `rsx_texture_reuse_tests --txp` uses a unique
color per texel and verifies all 32 guest attachment pixels after each of four
draws. Three draws rewrite the same guest program address, alternating TXP/TEX
with varying interpolated W. The fourth swizzles an inline constant to use
a negative divisor. Texture unit 0 is disabled; guest unit 7 supplies the data.

Sources:
- [PSL1GHT fragment opcode encoding, rev. 57d5fc47](https://github.com/ps3dev/PSL1GHT/blob/master/common/librsxcgc/common/rsx_fp_ucode.h).
- [NV_fragment_program, section 3.11.5.40](https://registry.khronos.org/OpenGL/extensions/NV/NV_fragment_program.txt).
- [SPIR-V 1.0, OpImageSampleProjImplicitLod](https://registry.khronos.org/SPIR-V/specs/1.0/SPIRV.html#OpImageSampleProjImplicitLod).
