# Standalone plain-ELF diagnostic build

Configure a fresh build directory with `-DNOVA_OPEN_ELF_ONLY=ON`. This selects
a separate source allowlist and does not create the legacy nova, disc, launcher
or packaged-executable targets. Vulkan-Headers are required at build time.
For a native Release build:

```
cmake -S . -B build/open -DNOVA_OPEN_ELF_ONLY=ON -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release -DNOVA_VULKAN_HEADERS=<include-directory>
cmake --build build/open --config Release --parallel --target nova-open nova-open-demo
ctest --test-dir build/open -C Release --output-on-failure
```

The binary is in `build/open/bin/Release` and the fixture in
`build/open/fixtures/demo.elf`. Its generator, `MakeDemo.cpp`, writes an
original ELF header plus three PPC64 instructions to return 42. No external
game, firmware, SDK output, or downloaded demo is embedded. Do not ship the
generator, test fixtures for invalid-input cases, build tree, or link map as
runtime dependencies. The map remains available for build provenance and QA.
The user-facing instructions are in `README-RU.txt`.

This build accepts only `--help` and `--elf <plain-ELF>`. It rejects a
directory, non-ELF input, incorrect class/endian/version, and unsupported ELF
layouts. The reader caps a regular input at 256 MiB; the runtime executes
with a 20,000,000-step budget. It has no fallback to another file format or
external module search. `PRXImports.cpp` reads import metadata from the
already-loaded plain ELF in guest memory; it is not a file loader. By default no native
video/audio extras, package reader, external profiles, or disc boot options
are selected. The host tool is a console diagnostic, not a graphical launcher.


## Optional real MPEG-2 and AVC decoding

Set `-DNOVA_MPEG2_DECODE=ON` alongside `-DNOVA_OPEN_ELF_ONLY=ON` to
link the **in-process** decoder into the same plain-ELF runner. Configure
with pkg-config and development packages for libavcodec >=59, libavutil
>=57 and libswscale >=6; a command-line ffmpeg executable is not enough.
For shared libraries, the matching runtime libraries (including any required
DLLs on Windows) must be present at launch. No FFmpeg library or movie is
shipped here. Audio, demux, loader and input-format selection are unchanged.

Open guest programs may import the six implemented VDEC calls under
`libvdec` (or the earlier `cellVdec` alias). A missing codec or an
unimplemented function does not get a no-op handler. The default build
without FFmpeg does not resolve these imports. For generated guest movie
fixtures and pixel comparisons, see [the decoder tests](../docs/mpeg2-host-decode.md).

After running `mpeg2_native_reference` and `avc_guest_reference` in a
separate regular test build, configure the open build with
`-DNOVA_OPEN_VIDEO_TEST_FIXTURES=/absolute/path/to/the/regular/build/tests`
to add two optional CTests. These boot the locally generated test ELF files
through `nova-open --elf` and require all 25 MPEG-2 and 18 AVC movie flips,
zero 3D draw-backed flips, and guest exit 42.
