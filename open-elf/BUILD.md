# Standalone plain-ELF diagnostic build

Configure a fresh build directory with `-DNOVA_OPEN_ELF_ONLY=ON`. This selects
a separate source allowlist and does not create the legacy nova, disc, launcher
or packaged-executable targets. Vulkan-Headers are required at build time.
For a native Release build:

```
cmake -S . -B build/open -DNOVA_OPEN_ELF_ONLY=ON -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release -DNOVA_VULKAN_HEADERS=<include-directory>
cmake --build build/open --config Release --parallel
ctest --test-dir build/open -C Release --output-on-failure
```

Build the default target when running CTest: naming only `nova-open` and
`nova-open-demo` leaves out independently built test helpers. On Windows,
`build-native.ps1` and `build-launcher.cmd` select the legacy build, not this
standalone runner.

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
already-loaded plain ELF in guest memory; it is not a file loader. No native
video/audio extras, package reader, external profiles, or disc boot options
are selected. The host tool is a console diagnostic, not a graphical launcher.
