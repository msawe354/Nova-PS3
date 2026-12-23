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
already-loaded plain ELF in guest memory; it is not a file loader. No native
video/audio extras, package reader, external profiles, or disc boot options
are selected. The host tool is a console diagnostic, not a graphical launcher.

### Watch one guest RAM word (plain ELF runner only)

Set `NOVA_OPEN_WATCH_WORD` to an aligned hexadecimal **guest-effective**
address in readable static RAM before running an open ELF. No default address
is watched. This opt-in diagnostic uses the interpreter even when JIT is
enabled, so it is not a performance mode. Clear the variable to return to
normal execution. Example for an authored fixture in PowerShell:

```powershell
$env:NOVA_OPEN_WATCH_WORD = '0x20000'
try { .\nova-open.exe --elf .\guest.elf } finally { Remove-Item Env:NOVA_OPEN_WATCH_WORD }
```

`NOVA_OPEN_WORD` records only the chosen address, observed zero/nonzero/unmapped
state, thread ID, PC and the count of confirmed D-form word stores. An initial
zero is an observation after ELF startup, not evidence of a missing initializer.
A successful aligned `lwz/lwzu` or `stw/stwu` of the selected word is reported
even if the value stays the same. Other completed instructions, HLE calls, or
syscalls can be reported as *changed* when their boundary snapshots differ.
For `between-steps`, thread and PC identify the **observer**, not the writer;
a scheduler/device may have run. Transient changes within a step, alias accesses,
same-value non-D-form stores and reads through other paths are not tracked as
individual accesses. No trace entry alone proves that no earlier writer existed.
The trace prints at most 64 events plus a summary. The first confirmed D-form store, first observed
change and number of reads before the first confirmed store survive the cap.
The watch never prints the word
contents or nearby guest data. Only the separate open runner compiles this feature.
