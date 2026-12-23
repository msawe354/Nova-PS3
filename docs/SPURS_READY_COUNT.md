# SPURS workload ready-count updates

The [PSL1GHT export table](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libspurs/exports.h)
identifies ReadyCountSwap, ReadyCountAdd and ReadyCountCompareAndSwap. Each is
a guest PPU operation on an existing workload's byte-sized ready count. The
old value is written as a big-endian 32-bit word before dispatch can consume
the new count. A failed comparison returns the observed value without scheduling
new work. The [open reference](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/Modules/cellSpurs.cpp)
defines add's signed 32-bit result and clamp to 0–255. The NOVA scheduler
serializes updates at guest instruction boundaries; this is not a general
host-parallel SPURS implementation.

A compiled open PPC64 ELF allocates its own SPURS group and workload using imports, then exercises all three operations with JIT off and on. Separately, the original scheduler fixture invokes each import from guest PPU instructions. It covers
matching/nonmatching CAS, signed increments and saturation, shutdown, bad IDs,
null and inaccessible outputs, and neighboring output bytes. On one synthetic
SPU two permits execute the original counter program twice; the PPU test checks
the count in local store rather than counting host calls. The test uses no
commercial game data and does not measure gameplay frame rate.
