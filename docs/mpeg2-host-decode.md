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
YUV420 (format 3), ARGB32 (0), RGBA32 (1), or packed UYVY422 (2) for an
even width. UYVY stores four bytes per two pixels (U0, Y0, V0, Y1); it keeps
the decoded YUV range and does not apply RGB alpha. H.264 and MPEG-2 PPC
callback tests compare every packed byte, including the last pair on each
row, with an independent FFmpeg CLI conversion. This is an output conversion,
not support for 4:2:2 compressed source pictures or a hardware chroma-filter
measurement. For packed color the
[libswscale adapter](https://ffmpeg.org/doxygen/7.1/group__libsws.html) uses
the guest-selected BT.601/BT.709 matrix and alpha. MPEG input defaults to studio
range unless the decoded frame explicitly indicates full range. These conversions
are compared against FFmpeg, not a PS3 hardware capture. The bridge follows the public
[PSL1GHT structures](https://github.com/ps3dev/PSL1GHT/blob/560cfc56/ppu/include/codec/vdec.h).
It supports the no-timestamp convention exercised in the
[PSL1GHT sample](https://github.com/ps3dev/PSL1GHT/blob/560cfc56/samples/video/vdectest/source/main.c):
both words of each timestamp are all ones. Present PTS/DTS in the supported
33-bit MPEG clock range are read as two big-endian words, low word first, as
the header specifies and [Movian uses](https://github.com/andoma/movian/blob/master/src/arch/ps3/ps3_vdec.c).
PTS and DTS are independent; a present zero is not missing. The tests assign
guest timestamps by independent FFprobe display-order offsets, including
B pictures, delayed frames, high-bit timestamps and the all-ones 33-bit
maximum. Out-of-range clocks and nonzero codec-specific data are rejected. The opaque user-data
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

## H.264/AVC access units

The same opt-in host library also accepts complete AVC picture access units
through `VideoDecoder(VideoCodec::AvcAnnexB, sink)`. The tested subset is
8-bit YUV420p Main profile in Annex B format. SPS/PPS can be in the first
picture AU, or submitted separately before the first picture, together or
in successive commands (the [Movian PS3 backend](https://github.com/andoma/movian/blob/master/src/arch/ps3/ps3_vdec.c)
submits its initial configuration this way). Parameter-only startup packets
are validated with FFmpeg's [decoder initialization data](https://ffmpeg.org/doxygen/7.1/structAVCodecContext.html). They produce AUDONE
but no picture; their timestamps or user tags do not attach to the next
picture. No parser error is suppressed. The initial parameter block is
bounded to 256 KiB and 32 submissions. After a picture is sent, an active
decoder is not replaced to accept a new standalone setup block; mixed
parameter-and-picture AUs continue through the normal decode path.
It uses the H.264 decoder in the installed libavcodec, not a test subprocess.
The companion `AvcAnnexBUnits` accepts arbitrary reads from a raw Annex B byte
source. It uses the installed [FFmpeg parser API](https://ffmpeg.org/doxygen/7.1/group__lavc__parsing.html)
in-process, keeps bounded input/lookahead, copies emitted AUs, and flushes at
EOF. Raw elementary streams supply no container PTS/DTS; none are invented.
This is **not** an avcC/MP4/PAMF demuxer or a complete guest API.

    build/video/src/nova_mpeg2_yuv --avc-annex-b my-generated.h264 > frames.yuv

The legacy tool name is retained; without the switch it still selects MPEG-2 PS.

For the independent reference, enable `-DNOVA_AVC_REFERENCE_TEST=ON` with the
two video options above, build `avc_guest_decode_tests`, and run
`ctest -R avc_guest_reference`. A locally installed external FFmpeg with
libx264 generates an 18-picture 128×72 Main-profile sequence with B pictures.
FFprobe is an oracle only. Nova’s native parser is fed at most 1, 37, or
4096 bytes per read; its AU sizes must match FFprobe and the per-picture tag
must follow the expected coded offset in display order. The decoder reads the
AU snapshots from guest RAM and writes decoded YUV back to it; every sample is compared against a separate reference decode.
Neither an encoder nor any media assets are shipped or used by the backend.

## PAMF video and optional stereo LPCM input

    build/video/src/nova_mpeg2_yuv --pamf my-generated.pam > frames.yuv

Accepts the tested PAMF 0041 subset: one grouping period, one group, one
ordinary video PES stream (MPEG-2 or Annex B AVC) and an optional 16-bit,
48 kHz stereo LPCM track in either order; exact sector lengths and
bounded nested and entry-table extents. It identifies the codec/stream ID from
the header and exposes only the declared program-stream payload. AVC is
reassembled across PES boundaries before decoding. This diagnostic returns
pixels, not synchronized playback: it does not implement a presentation clock,
seeking, alternate audio formats or guest cellDmux imports.

The external [PAMFtool](https://github.com/ravenDS/PAMFtool/releases/tag/v1.6.0)
(GPLv3, not a Nova dependency) is used **only** as an optional independent muxer
on clips generated from lavfi. With the AVC reference options, set
`-DNOVA_PAMF_ORACLE=/absolute/path/to/PAMFtool` and run
`ctest -R pamf_generated_reference`. The external program needs the .NET 8
runtime. Tests compare all decoded planes of MPEG-2 and H.264 clips generated
with and without entry-point tables. No PAMFtool code, binaries, source media,
console material or test output is included in the repository.


    build/video/src/nova_pamf_pcm my-generated.pam > stereo.s16le

The PCM diagnostic works without FFmpeg, selects the LPCM private substream
declared in the header, and produces interleaved signed 16-bit little-endian
left/right samples at 48 kHz. It preserves split samples across packets and
rejects partial final stereo frames. It does not play audio, model the audio
clock, decode ATRAC3+ or implement guest cellAdec. In the opt-in PAMF
reference test, independently muxed AVC and 720 ms of distinct synthetic
left/right tones share one file. The 18 video frames are compared with the
original video reference, and all 34,560 PCM stereo frames with the original
WAV sample data (no encoding loss, no extra padding).

## Guest metadata queries (not guest decoding)

The HLE resolver exposes three size-query `cellPamf` imports for version
0041: `cellPamfGetHeaderSize` (0xca8181c1),
`cellPamfGetStreamOffsetAndSize` (0x44f5c9e3) and `cellPamfGetHeaderSize2`
(0x90fc9a59). Guests can explicitly load/query/unload the limited HLE module through
`cellSysmodule` (ID 0x12); this does not make unimplemented imports resolvable.
The first two size queries read just the 16-byte
container prefix. HeaderSize2 can return the minimum header through the end
of the declared sequence metadata, excluding entry tables and trailing sector
padding; only then is an additional size word read. Sizes in guest memory are 64-bit big-endian byte counts,
not sector counts. A supplied nonzero file size must match the full extent;
an omitted output is not touched. All requested writable ranges are checked
before either is changed. A malformed prefix, unsupported version or bad
guest pointer is rejected. These prefix queries do not validate nested tracks
or claim the entire movie is valid. Full verification, timestamp seeking, demux
and decode imports are not registered by this implementation.

`ctest -R pamf_metadata` runs an original guest ELF through Nova's normal
import loader in interpreter and JIT modes. With the external muxer enabled,
`pamf_generated_reference` also passes the generated A/V file's actual prefix
and size through the same ELF. Direct tests cover out-of-range memory and
64-bit results larger than 4 GiB without allocating or reading those extents.

The mounted test runs another original PPU ELF that uses LV2 file calls on a
temporary test-only `/dev_bdvd`: open the generated file, get its length, read
the prefix and sequence size, call the three HLE imports, seek to the actual
returned data offset, recognize the first MPEG pack and close the file. The
host does not supply a decoded header or a prefilled input buffer. A generated
empty pack exercises this without external dependencies; with the optional
muxer it also runs against the independent two-track A/V fixture. This is a
guest read and metadata/seek check, not guest video or audio playback.

The guest can also call `cellPamfStreamTypeToEsFilterId` (0x01067e22) for
AVC, MPEG-2 or LPCM and channels 0–15. It writes the complete four-word
big-endian filter, including the AVC discriminator used with shared video PES
IDs. Other types are outside this subset. In the external two-track test, the
native program-stream reader checks the guest-produced filters against the
actual multiplexed packets, including all 138,240 bytes of stereo payload;
this is not a guest `cellDmux` decoder.

### Guest discovery of tracks

A guest no longer needs to know the type or channel in advance. The supported
0041 subset implements `cellPamfReaderInitialize` (0xb8436ee5),
`cellPamfReaderGetNumberOfStreams` (0x37f723f7),
`cellPamfReaderSetStreamWithIndex` (0x461534b4),
`cellPamfReaderGetStreamIndex` (0x041cc708), and
`cellPamfReaderGetStreamTypeAndChannel` (0x9ab20793). The 128-byte guest
reader holds the selection and pointers into its still-live guest header;
copying it creates an independent selection, without a host address registry.
Index zero initially means the first track in file order, not necessarily the
video. The directory parser is shared with the host diagnostic and stops
after the last track descriptor. It does not consume a payload, entry table,
or unreadable bytes beyond the declared minimum header.
Only normal/minimal-header initialization (attributes 0/2) is supported.
Verification requests fail explicitly; this is not a firmware-level verifier.
The mounted PPC test gets the minimum size, reads that many bytes through
LV2, enumerates both tracks and uses the types/channels it actually discovered
to obtain the filters checked against real packets. A reversed directory with
nonzero channel numbers and two copied guest readers is tested separately.

### AVC timestamps from a program stream

`AvcPesUnits` keeps the original 33-bit 90 kHz clocks of the selected video
PES. Per [ITU-T H.222.0](https://www.itu.int/rec/T-REC-H.222.0), a clock applies
only to the first AVC access unit starting inside that PES, not necessarily
to the first bytes of an AU returned by the next read. The parser tracks stream
byte ranges, including split delimiters and multiple AUs sharing a packet.
Raw Annex B has no PES clocks. Missing timestamps remain absent; no rate is
assumed. The standalone decoder prints a count of output pictures that actually
had a PTS; this is not a playback schedule or an FPS measurement.

The external reference test compares each AVC AU size, original PTS and DTS,
and each decoded frame's PTS in display order against separate FFprobe reads of
the generated multiplexed input. An independent stress fixture covers a zero
PTS, a 33-bit timestamp, a clocked AU whose start code crosses packet boundaries,
and irrelevant second-stream clocks. Malformed/dense timestamp input is rejected.

`cellPamfReaderGetStreamInfo` (0x67fd273b) now returns the selected track's
guest-format record: 32 bytes for AVC, 24 for MPEG-2, and 8 for the supported
stereo LPCM. Codec enum values are not Hz or literal sample widths. Coded
macroblock dimensions must not be treated as display dimensions; the generated
AVC fixture is 128×80 coded and 128×72 after cropping. The generated MPEG-2
fixture is 112×80 coded but 98×66 samples. Tests compare both to FFprobe of the
original elementary streams, exercise extended aspect ratios and color fields,
preserve ABI padding, and reject a too-small or unwritable result buffer before
any field changes. `cellPamfReaderGetEsFilterId` (0x71df326a) returns the filter
for that same selection, without requiring a separate type/channel call.

## Guest-loaded native decoder provider

With `NOVA_MPEG2_DECODE=ON`, a guest loading sysmodule 0x24 (MPEG-2) or 0x25
(AVC) gets a provider for the corresponding installed libavcodec decoder. It
does not claim a loaded decoder if that codec is missing. With the option off,
the original platform path is unchanged; FFmpeg is not required for the
default build. The native adapter now owns the real decoder's sequence,
separate per-session picture and notification queues, and validated guest AU
and picture transfers. Four waiting pictures apply backpressure before another
AU is accepted. Draining produces delayed reordered pictures exactly once.
Output storage and pending notifications have separate hard bounds. A failed
guest picture destination does not discard the queue head.

The lower-level reference tests still feed guest AU descriptors directly to two
independent native sessions, overwrite submitted input, force backpressure,
drain and compare every output byte. A second test constructs an original
PPU ELF and binds **six guest imports** under the [PSL1GHT library
name `libvdec`](https://github.com/ps3dev/PSL1GHT/blob/560cfc56/ppu/sprx/libvdec/config.h)
(the historical name `cellVdec` remains an alias for these same implementations): `cellVdecOpen`, `cellVdecStartSeq`,
`cellVdecDecodeAu`, `cellVdecGetPicture`, `cellVdecEndSeq`, and
`cellVdecClose`. The program supplies a mapped, 128-byte-aligned workspace,
a callback function descriptor and a context argument. Each open handle has a
separate persistent cooperative guest PPU worker with a stack, TOC and TLS.
The guest submits up to three AUs before waiting for acknowledgments.
AUDONE, PICOUT, SEQDONE (or decoder ERROR) wake this worker. Its guest
PICOUT callback uses the real GetPicture import; an invalid output pointer
does not consume the frame. An explicit GetPicture with a valid format and a
null destination consumes precisely one decoded picture without writing pixels,
as [Movian does on a guest-requested skip](https://github.com/andoma/movian/blob/master/src/arch/ps3/ps3_vdec.c).
A second guest callback test discards one real frame, checks that its output
and address zero were untouched, and compares all remaining pictures in order.
NOVA does not discard any picture automatically. The test checks the callbacks' handle, context,
stack and return path, reopens neither the module nor the decoder implicitly,
and verifies every resulting byte in guest RAM against the separate FFmpeg
reference for two generated streams: 18 AVC and 25 MPEG-2 frames.

This is a limited opt-in implementation for normal-mode MPEG-2 MP@ML/MP@HL and AVC
levels 3.0/4.2 with one SPU hint. Decoding itself is synchronous on the host;
no dedicated host decoder/SPU thread is emulated. Codec-specific AU arguments are not supported. QueryAttr (including
firmware-specific workspace/version values), GetPicItem, guest demux/decode
integration, and retail game playback are **not established** by this test.
The guest fixture passes known workspace and complete generated access units;
it is not a game and provides no game FPS measurement.

### Booting a generated opening movie through guest GCM

Each optional reference test also generates a second original guest ELF at
`tests/mpeg-native/movie.elf` or `tests/avc-reference/movie.elf` below the
build directory. Run it with that build's `nova --elf <path>`; on Windows,
set `NOVA_WINDOW=1` to request the Vulkan frontend. No host-created GCM
context, prepared framebuffer or presenter is required to boot either ELF.
Its guest startup code loads GCM, initializes command memory, registers two
local display buffers and a flip handler. Its PICOUT callback gets real
ARGB pictures directly into alternating guest video buffers, appends the
ordinary GCM flip packet, publishes FIFO PUT and waits for the flip handler.
A completed flip is eligible for presentation even before the first RSX 3D
draw: decoder-written or CPU-written pixels do not require a draw call.

A headless frontend compares **every** delivered ARGB pixel against an
independent FFmpeg conversion, in order. The two CLI tests also require
18/25 completed flips respectively, zero draw-backed flips and PPU exit 42.
This verifies movie scanout and the frontend handoff, not a physical Windows
monitor, a 3D game scene, movie timing, or a retail launch. The generated
ELFs embed AUs of our own clips; they do not exercise a guest demuxer.

If a later access unit fails after a picture has been announced, that already
decoded picture remains available through GetPicture until consumed or the
failed handle is closed. The failed session does not accept new input or emit a
successful sequence end; no pictures still held inside FFmpeg are synthesized.
The open guest regression queues four AVC access units and then a truncated
slice. It reads every earlier PICOUT after the error callback and compares the
guest bytes to the original YUV reference.

The ordinary MPEG-2 Open also accepts the documented Main Profile @ High
Level requested by the [Movian PS3 video backend](https://github.com/andoma/movian/blob/master/src/arch/ps3/ps3_vdec.c).
The handle keeps its selected spatial limit (MP@ML: 720×576; MP@HL: 1920×1088,
per [H.262, clause 8](https://www.itu.int/rec/T-REC-H.262)).
This is not a complete stream-conformance validator. The regression verifies a
real FFprobe-identified MP@HL 1280×720 stream: six pictures including B frames
and 8,294,400 reference YUV bytes. A main-level handle announces none of these
HD pictures; an unknown profile/level does not receive a handle.
The same guest also writes six ARGB pictures into two alternating 4 MiB GCM
display buffers. All 22,118,400 presented bytes match the separate FFmpeg
reference. The generated `tests/mpeg-native/high-movie.elf` boots through
the CLI and produces six video flips (no triangle draws). The separate
open-only runner can use it as an extra `NOVA_OPEN_VIDEO_TEST_FIXTURES` test.

When the backend supports FFmpeg's packet-to-frame opaque references, each
decoded picture also owns the *original* AU's PTS and DTS alongside its optional
64-bit userdata. A missing clock is not inferred from frame order or the next
packet's DTS. Standalone SPS/PPS have no output record. Backends lacking this
capability leave source clocks unavailable. This is a prerequisite for picture
metadata, not an implementation of the guest GetPicItem export.
