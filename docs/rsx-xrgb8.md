# Linear X8R8G8B8 drawing

[ClassiCube's PS3 SetRenderTarget](https://github.com/ClassiCube/ClassiCube/blob/master/src/ps3/Graphics_PS3.c)
selects [PSL1GHT surface format 5](https://github.com/ps3dev/PSL1GHT/blob/f649a08f/ppu/include/rsx/gcm_sys.h).
This is the opaque X8R8G8B8 variant, distinct from the zero-alpha format 4.
The open [RPCS3 surface-format mapping](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/RSX/GL/GLRenderTargets.cpp)
also distinguishes constant-one and constant-zero X formats. Format 4 is
not enabled by this change.

NOVA now accepts format 5 on its existing single linear color-target draw
path. The fragment still supplies the source alpha for testing and blending;
RGB destination-alpha factors use one rather than an arbitrary guest X byte.
Alpha writes and alpha clears do not change RGB or the spare byte. Preserving
the backing X is a deterministic emulator policy for otherwise unused bits,
not a measurement of native PS3 memory behavior. ARGB8 remains a four-channel
attachment. No additional MRT, MSAA, texture format or depth format support
is implied.

The original FIFO regression checks scissored writes and clears, individual
masks, source alpha test, and source/destination blend factors against
different X bytes in each pixel. The compiled indexed panel runs through
`nova --elf` with legacy ARGB8, nominal-pitch SWZ on ARGB8, and nominal-pitch
SWZ on XRGB8, with the interpreter and JIT. Guest VRAM and display capture
are independently checked; display captures are opaque by design.
