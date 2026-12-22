# Running a plain PSL1GHT ELF

The static ELF loader accepts discontiguous data or code in the high user window
[0x10000000,0x30000000). Only the actual PT_LOAD ranges receive guest access.
Backing is charged in 64 KiB chunks to the same fixed RAM budget as low
segments and the stack. Holes and the backing's low alias are inaccessible.
PPU loads/stores/fetches, scatter/gather VFS and normal SPU DMA use the
translation; helpers that require low identity addresses are not all ported.
This is not a general-purpose virtual address space or dynamic ELF loader.

For the SysV/flags-zero ELF produced by PSL1GHT, the linker's entry is a
24-byte read-only CRT record, **not** the normal PPC64 three-doubleword
function descriptor. The two big-endian words identify the same instruction
entry, followed by 16 zero bytes. Require the matching file-backed process
parameter (size, magic, version 0x9000), executable file-backed target and
declared stack. The CRT itself sets r2. Ordinary direct-entry ELFs and the
previous Cell descriptor convention remain distinct.

Primary implementation references: PSL1GHT
[crt0.S](https://github.com/ps3dev/PSL1GHT/blob/57d5fc4/ppu/crt/crt0.S),
[lv2.ld](https://github.com/ps3dev/PSL1GHT/blob/57d5fc4/ppu/crt/lv2.ld),
[sys/process.h](https://github.com/ps3dev/PSL1GHT/blob/57d5fc4/ppu/include/sys/process.h).

## Open game checkpoint, 2026-12-22

Only the separate plain ELF from the official [ClassiCube PS3 CI build](https://github.com/ClassiCube/ClassiCube/actions/runs/51013144491)
for source b234c4f was used. The archive checksum was matched against the
digest on that official run; the extracted ELF checksum was also verified.
Neither binary is included here.

- Base 22646dd: `nova --elf ClassiCube-PS3.elf` failed at PT_LOAD.
- Sparse mapping alone: failed at the non-executable entry record.
- With verified CRT startup: PPU starts at 0x103f8, enters the startup
  constructors and reaches the sysSpinlockInitialize import stub. With JIT
  enabled or disabled it faults on instruction fetch at 0x7c0802a4, LR
  0x10f778. The raw link output contains zero function counts in its import
  records; the unbound stub dispatches through its own first instruction.
  A zero import count from static inspection is **not** evidence of success.
- No renderer output, game menu, gameplay, or frame rate established.

Release regression: 82/82 CTest passed on Linux x86-64, including the sparse
startup tests, Mesa lavapipe Vulkan tests and FFmpeg reference tests.

## Raw import records

In the SDK's plain link output a .lib.stub record can describe a library with
a zero count and nonempty NID and function-slot arrays. For the documented
44-byte function-only layout, the next library's NID start (or section end)
bounds the run; its independent slot run must contain exactly as many words.
The two arrays need not order libraries alike. The loader validates the named
ELF section ranges against the actual file-backed PT_LOAD ranges and rights,
requires valid aligned targets in .sceStub.text, and stages host bindings
without modifying any guest code, data or source file. It refuses to infer
counts when section evidence is absent, contradictory or malformed. References:
PSL1GHT [exports.S](https://github.com/ps3dev/PSL1GHT/blob/57d5fc4/ppu/sprx/common/exports.S)
and [linker.c](https://github.com/ps3dev/PSL1GHT/blob/57d5fc4/tools/sprxlinker/linker.c).

For the same unmodified ClassiCube ELF, static checking now finds six
libraries, 398 imports: 91 existing HLE bindings, 307 missing, zero invalid
addresses. These are static counts, **not** 307 functions proven necessary to
reach the menu. Both JIT and interpreter reach the same first missing call:
sysPrxForUser / sysSpinlockInitialize, NID 0x8c2bb498, PC 0x10f750.
No game frame was observed. The regression fixture independently runs a real
existing HLE string operation through an inferred import and rejects malformed
ranges, record counts and targets. Windows has not been tested for this change.

Release regression: 83/83 CTest passed on Linux x86-64 with Mesa lavapipe and FFmpeg.

## Static TLS for the first PPU

The default user thread may reference thread-local data before any HLE TLS
call. With the original ELF, after a working spinlock initialization the
guest's newlib __getreent loads through r13 minus 0x7000; an unset r13
caused an unmapped read. A TLS template is not a stack address or an ordinary
data segment alias. The loader now sets up a private, aligned block from
the declared file-backed initialization image, zeros the remaining bytes,
and initializes r13 without replacing startup arguments. A pure .tbss template
has no file bytes to map. Malformed sizes, offsets, bounds, permissions and
unsupported alignment are rejected. Only naturally aligned static templates
up to 1 MiB alignment are supported; this is not dynamic TLS or a DTV.

References: [ELF gABI §7.7](https://gabi.xinuos.com/elf/07-pheader.html#thread-local-storage),
[PowerPC64 TLS ABI note](https://sourceware.org/legacy-ml/libc-alpha/2003-02/msg00211.html),
and the [PSL1GHT startup code](https://github.com/ps3dev/PSL1GHT/blob/57d5fc4/ppu/crt/crt0.S).
The open regression reads initialized and zero-fill data via r13 in guest
code and verifies that the read-only original image is not the thread's storage.

With published loader and 330 reservation handling combined locally with the
spinlock implementation on integration base 3ded777, the unchanged ClassiCube
ELF advanced beyond __getreent in both interpreter and JIT. Guest code
initialized/locked lightweight mutexes, requested a 1 MiB RAM object, and
reached syscall 337 (sysMMapperSearchAndMap) at PC 0xf5858. This combined run
did not render a game frame; the loader/TLS branch in isolation does not
include the separately developed spinlock implementation.

## LV2 search and map (337)

[PSL1GHT memory declarations](https://github.com/ps3dev/PSL1GHT/blob/57d5fc4/ppu/include/sys/memory.h)
and [newlib sbrk caller](https://github.com/ps3dev/PSL1GHT/blob/57d5fc4/ppu/librt/sbrk.c)
define the call used by this title. The initial address names a reserved VM
area, not an arbitrary free hint. The bounded implementation finds the first
suitable aligned gap in that area and uses an existing object's real backing.
It honors read-only/read-write flags, never charges RAM twice, and rejects bad
output before installing any mapping. Repeated aliases of the same object are
not implemented and return busy rather than claiming support.

Integrated actual run (loader, spinlock and static TLS): both JIT and
interpreter progressed from syscall 337 into the original game's Platform_Init.
They reached cellSysmoduleLoadModule(SYSMODULE_NET), NID 0x32267a31, PC
0x1116d0; the current stop is "unimplemented system module 0". See the
[original platform initialization](https://github.com/ClassiCube/ClassiCube/blob/b234c4f/src/ps3/Platform_PS3.c#L486-L505).
No menu, gameplay frame, network connection or FPS is implied. An independent
PPC64 ELF invokes LV2 using real allocated objects, checks aligned gap selection
and unmap/remap, RO protection, invalid input and preservation of the RAM quota.

## Static GCM startup and high configuration output

PSL1GHT's [GCM initializer](https://github.com/ps3dev/PSL1GHT/blob/57d5fc4/ppu/include/rsx/gcm_sys.h)
accepts a caller-allocated IO region, a command size and a context output.
[ClassiCube's renderer](https://github.com/ClassiCube/ClassiCube/blob/b234c4f/src/ps3/Graphics_PS3.c#L154-L171)
imports it directly, without an explicit GCM sysmodule load. GCM is a
[default system module](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/Modules/cellSysmodule.cpp).
In the plain PSL1GHT loader only a parsed, executable import of that specific
implemented initializer makes the service resident. A guest implementation
takes precedence. No import fabricates the RSX context. The existing HLE
still validates guest memory, creates the FIFO, maps IO and allocates local
display memory. Explicit unload and direct/non-PSL1GHT ELF behavior are not
changed. GCM checks guest-effective (not host physical) output addresses.

An independent open ELF exercises the static import and an actual 32 MiB
mapping made from two LV2 objects, including a missing or read-only tail,
an invalid command size and a duplicate init. It verifies the FIFO pointers,
IO translation and configuration delivery into high writable guest data,
while rejecting partial, RO and hidden-alias destinations.

Integrated Linux run with offline NET and keyboard: the unmodified game
completed GCM initialization (1 MiB command, 32 MiB IO), obtained its
configuration, selected VSYNC and set two display buffers. Its next unresolved
import was gcmResetFlipStatus, NID 0xb2e761d4, PC 0x10b750. Interpreter and
JIT agreed. Registering display buffers did not present any game frame.
