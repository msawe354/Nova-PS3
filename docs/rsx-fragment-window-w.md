# Fragment WPOS.wwww on the 2D Vulkan attachment path

Register WPOS is a rasterizer input, not a location to link to a vertex
varying. The supported .wwww swizzle takes the reciprocal of interpolated
clip W from SPIR-V BuiltIn FragCoord.w. Position X, Y and Z reads remain
explicitly unsupported: X/Y require matching guest origin and pixel-center
conventions, and Z must be verified against the guest depth range.

The public PS3 [linear fog shader in ClassiCube](https://github.com/ClassiCube/ClassiCube/blob/master/misc/ps3/ps_textured_linear.fcg)
uses reciprocal WPOS.w to calculate depth. This change only exposes that
input; it does not assert that the program or game runs end to end. No game
assets or shader instructions are included.

`rsx_texture_reuse_tests --wpos` submits an original full-coverage triangle
with unequal clip W through guest FIFO. Its 8x4 readback is compared to the
screen-space interpolation of reciprocal vertex W at every pixel, with no
UNORM rounding ties. It also checks that no user varying is required and that
an unsupported WPOS swizzle still fails translation.

References: [NV_fragment_program, clip W interpolation](https://registry.khronos.org/OpenGL/extensions/NV/NV_fragment_program.txt)
and [Vulkan FragCoord](https://docs.vulkan.org/refpages/latest/refpages/source/FragCoord.html).
