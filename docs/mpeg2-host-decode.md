# Optional host MPEG-2 decode

NOVA's MPEG-2 Program Stream reader selects stream 0xe0 and its access-unit
assembler feeds complete coded pictures to the optional libavcodec adapter.
The adapter returns owned, tightly packed 8-bit YUV420p samples in display
order, with the supplied 90 kHz presentation timestamp when available. It does
not infer missing timestamps. A sequence must be drained to receive delayed
pictures. Unsupported pixel formats and corrupt decoded pictures are errors;
nothing substitutes black frames or reports a successful guest call.

Build on a host with pkg-config and the development packages for libavcodec
(major 59+) and libavutil (57+) plus libswscale (6+), in addition to Nova's regular prerequisites:

    cmake -S . -B build/video -DNOVA_MPEG2_DECODE=ON -DNOVA_FFMPEG_TESTS=ON
    cmake --build build/video --target nova_mpeg2_yuv mpeg2_decoder_state_tests vdec_guest_memory_tests
    ctest --test-dir build/video -R 'mpeg2_(decoder_state|native_reference)' --output-on-failure
    build/video/src/nova_mpeg2_yuv my-generated.ps > frames.yuv

The diagnostic writes Y, U, V bytes to stdout and dimensions/frame count to
stderr. Check its exit status before using the result; a late error can leave a
partial output. No FFmpeg executable is run during decode. The optional test
uses the external CLI to **generate input and provide a comparison**, not
as Nova's execution path. A B-frame fixture exercises EOS drain and padded
row strides, and every output byte is compared. Do not enable either option
to retain the existing build with no FFmpeg dependency.

This implements a host backend, not a complete guest cellVdec or PAMF stack.
Guest callback dispatch and audio/video sync are not implemented here. These
tests do not show any game running.
No codec sources, libraries or media inputs are redistributed here. See
[FFmpeg's API](https://ffmpeg.org/doxygen/7.1/group__lavc__encdec.html) and
[its licensing guidance](https://ffmpeg.org/legal.html): licensing depends on
the FFmpeg build, including whether GPL or nonfree components were enabled.
Consult the terms of the actual linked build before redistribution.

## Guest memory bridge (not an HLE registration)

The optional library can snapshot a 40-byte guest access-unit descriptor and
its compressed data, and copy a decoded picture into guest RAM using planar
YUV420 (format 3), ARGB32 (0), or RGBA32 (1). For packed color the
[libswscale adapter](https://ffmpeg.org/doxygen/7.1/group__libsws.html) uses
the guest-selected BT.601/BT.709 matrix and alpha. MPEG input defaults to studio
range unless the decoded frame explicitly indicates full range. These conversions
are compared against FFmpeg, not a PS3 hardware capture. The bridge follows the public
[PSL1GHT structures](https://github.com/ps3dev/PSL1GHT/blob/560cfc56/ppu/include/codec/vdec.h).
It supports the no-timestamp convention exercised in the
[PSL1GHT sample](https://github.com/ps3dev/PSL1GHT/blob/560cfc56/samples/video/vdectest/source/main.c):
both words of each timestamp are all ones. Explicit timestamps and nonzero
codec-specific data are rejected, not silently discarded. The opaque user-data
value is read as a big-endian 64-bit value. With FFmpeg headers exposing
`AV_CODEC_FLAG_COPY_OPAQUE`, the caller can pass this value with each picture AU;
the decoder returns it on the corresponding output in display order (including
after EOS). It uses no guessed FIFO ordering, map keyed by PTS or reordering
of timestamps. A consumer requiring tags can check `supports_user_data()`: a
tagged submission on an older build explicitly fails; untagged decode still
works. Tests match FFprobe’s coded packet offsets for the displayed pictures.
Output is restricted to 128-byte-aligned guest buffers, matching the published
[PSL1GHT physical-console test](https://github.com/ps3dev/PSL1GHT/pull/209).
Permissions for the whole range are checked before writing any part of a picture. There is no handle allocator, callback/command queue,
or import resolver entry claiming the complete cellVdec lifecycle.

The regression additionally loads an original PPC64 ELF routine in the same
PPU, passes its decoded ARGB buffer to that routine, and lets guest instructions
copy pixels to local video memory and submit a FIFO flip. Both display buffers
alternate across 25 moving images. All scanout bytes must match the direct
container reference, including the supplied alpha. The test preconfigures the
display context; it does not boot a guest movie player, benchmark game FPS, or
open a physical window. These are CPU-produced pictures, not RSX triangle draws.
