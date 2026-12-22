# Open two-SPU vertex workload

The fixture runs an original PPU instruction stream through registered HLE
import stubs. The guest loads SPURS, creates a group with two workers and
a taskset, creates two distinct ELF32/SPU tasks, and joins both by their
returned IDs. Registers and local store are not initialized from the host
after dispatch. No firmware, game files, or external toolchain are needed.

* The producer DMA-loads 256 signed Q8 vertices, four per vector. It
  converts them to extended singles, applies an affine transform with
  FMA/FA/FS, writes 3,072 bytes to its peer's local store, sends a fenced
  SNR1 and waits for an acknowledgment.
* The consumer blocks in RDCH until the producer signals. It computes a
  second weighted coordinate, packs the sign-of-X comparison with GB,
  converts selected results back to fixed point, DMA-writes them into
  PPU memory and replies through SNR2.
* The test compares every output word against integer arithmetic, including
  64 packed masks, 159 positive-x vertices, tail guards, all import return
  codes and both join results (42). The same program runs with the PPU
  JIT disabled as well. The negative control withholds only the producer's
  signal: the guest exhausts its bounded wait with no output and neither
  join complete.

The previous interpreter (7f87b5e, before fused operations) cannot finish
this workload. This is an interpreter/SPURS/DMA integration checkpoint,
not RSX rendering, a compatibility claim, or a game FPS benchmark.

## Direct SPURS startup (open guest)

The five-argument `spursInitialize` import (0xacfc8dbc) and the
attribute-based import register the same cooperative workers and support the
same task and queue operations. This is the ordinary 4 KiB SPURS ABI, not
`Spurs2`. The open [PSL1GHT declarations](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede107618d624ee1ee665bf098ea05a/ppu/include/spurs/spurs.h),
[opaque object sizes and info layout](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede107618d624ee1ee665bf098ea05a/ppu/include/spurs/types.h)
and [export IDs](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede107618d624ee1ee665bf098ea05a/ppu/sprx/libspurs/exports.h)
are the API references; the PPC64 guest and worker implementation are NOVA code.

`spurs_startup_jit0` and `spurs_startup_jit1` launch the generated ELF via
`nova --elf`. It checks rejected startup, creates two workers, queries their
IDs and priorities, transfers a 16-byte payload through a two-slot LFQueue,
checks busy finalization until the event queue is detached, and reinitializes
the context with a different idle flag. `spurs_vertices_direct_start` dispatches
the same 256-vertex two-SPU computation as the attribute-based test through the
direct initializer. This is not game or FPS evidence.
