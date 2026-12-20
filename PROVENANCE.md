# Provenance and isolation

Earlier development included inspection of RPCS3 sources (CLI handling,
SPU opcode declarations and the repository layout) and use of a separate
RPCS3 runtime. The existing history is not certified clean-room work.
The earlier emulator and its firmware are not build inputs or runtime
dependencies of the standalone package.

## Independent implementation procedure

1. Record the public architecture reference, revision and relevant section
   or an original black-box test case for each new hardware behavior.
2. Keep source inspection separate from implementation. Supply independent
   implementers only with reviewed behavior descriptions and original tests.
3. Track prior exposure. Require independent reimplementation and review of
   affected modules before labeling any component clean-room.
4. Test with generated inputs. Keep firmware, game data, local paths and
   proprietary binaries out of commits.

## Publication checks

With Node.js 20+ and Git, run `node tests/integration/TestPublication.cjs` to test
the guard in an isolated repository. Run `pwsh -File scripts/install_publication_hook.ps1`
once per checkout to inspect the index before local commits. Existing hooks are
preserved. Run `node scripts/check_publication.cjs` before API publication too,
with the exact files staged. Use `node scripts/check_publication.cjs --history`
for all reachable local refs. This checks paths, binary content, sizes, common
credential patterns and hex strings. It cannot certify authorship, find every
secret or intercept remote API edits. Review the diff and staged paths manually.
Do not publish traces, local paths or game content. Report game FPS only for
measured guest frames with a scenario, revision, hardware and measurement window.

## Standalone changes

- ELF parser and PPU harness use hand-built test data in tests/unit/loader/TestELFLoader.cpp.
  This is a limited direct-entry test ABI.
- Vulkan diagnostic uses Khronos Vulkan-Headers 1.3.290 and
  @webgpu/glslang 0.0.15 as build dependencies. The compute shader
  follows the project's earlier texture test. It is not an independent
  validation of RSX hardware behavior.
- The Windows library uses .NET Framework and local disc metadata only.
  No contact with another emulator is needed.
- Independent review of the existing Cell implementation remains pending.

## SELF and kernel work

Public format references: [SELF](https://playstationdev.wiki/ps3/SPRX_File_Format)
and [LV2 syscall table](https://playstationdev.wiki/ps3/LV2_Functions_and_Syscalls).
Tests use a generated PPC64 image and a synthetic wrapper. Local disc header
inspection informed offsets and lengths. The loader does not verify signatures.
Syscall tests cover only a single process and thread. FIFO tests exercise
two method numbers with a synthetic packet, pending hardware validation.
No existing emulator runtime or source files were used as build inputs.

## Native execution and module dispatch

- The Windows x64 backend was implemented for this project. The differential
  oracle is NOVA's PPU interpreter. Matching it does not prove hardware accuracy.
- Function IDs were checked against the public [PS3 NID list](https://playstationdev.wiki/ps3/Nids.txt).
  TestFirmwareModules constructs its own ELF and already relocated tables.
  The record layout, direct-entry stubs and guest function descriptors are
  provisional until independently checked against additional homebrew.
- TestVirtualMemory uses a synthetic address space. Allocation flags, guest
  error values and the fixed RAM limit have not been validated on hardware.
- No external emulator sources were consulted for these changes. A separate
  reviewer has not certified the historical code or this implementation.

## Startup and audio

Module numbers and PCM buffer fields follow public PSL1GHT declarations
for [sysmodule](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysmodule/sysmodule.h)
and [audio](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/audio/audio.h).
TestStartup and TestPorts use synthetic memory. Port limits, guest errors
and single-threaded synchronization still require hardware validation.

## Memory, SPU and RSX

- The public PSL1GHT headers document [memory flags and syscall numbers](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/memory.h),
  [raw SPU offsets](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/spu.h),
  [GCM interfaces](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/gcm_sys.h)
  and [NV40 channel masks](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/nv40.h).
- Numeric SPU opcode fields were checked against the
  [Linux SPU opcode table](https://github.com/torvalds/linux/blob/v5.10/arch/powerpc/xmon/spu-insns.h).
  Tests construct their own instruction streams. Raw SPU scheduling is cooperative.
- [Game content declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/game.h)
  informed the disc metadata interface. Local HLE object layouts, error values
  and the memory budget are provisional. No firmware or game files are distributed.
- VMX operand encodings were checked against the
  [LLVM PowerPC instruction definitions](https://github.com/llvm/llvm-project/blob/main/llvm/lib/Target/PowerPC/PPCInstrAltivec.td).
  TestPPUVector exercises big-endian lane order and overlapping source and destination registers.
- SPURS group calls and sizes follow public [SPURS declarations](https://github.com/ps3dev/PSL1GHT/tree/master/ppu/include/spurs).
  The synthetic worker test directly supplies SPU instructions. It does not exercise
  a commercial taskset. The bootstrap priority and exit handler order are provisional.
- SPU execution was checked locally with an instruction and channel trace.
  The policy entry at 0xA00, local-store context, taskset attribute prefix,
  worker indexing and idle dispatch are experimental. No independent hardware
  comparison has been performed. The tests cover dispatch and lifecycle only.
  See the Linux [Cell MFC definitions](https://github.com/torvalds/linux/blob/v5.10/arch/powerpc/include/asm/spu.h)
  for command identifiers and the public [SPURS exports](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libspurs/exports.h).
- File metadata uses the public PSL1GHT [file ABI](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/lv2/sysfs.h),
  [export identifiers](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libsysfs/exports.h)
  and [LV2 numbers](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/file.h).
  User IDs, permissions and block sizes are virtual. All three timestamps use the
  last modification time.
- Session game data uses the PSL1GHT [game declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/game.h)
  and [export identifiers](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libsysgame/exports.h).
  The directory lifecycle and missing-data response are provisional. No persistent
  HDD install, temporary directory rename or PARAM.SFO serialization is provided.
- The legacy SPURS taskset attributes use an experimental prefix shared between
  the initializer, name setter and creation HLE calls. Tests verify argument,
  name, priority and contention transfer. The layout has no hardware validation.
- The sys_io alias uses the existing NOVA pad handlers. Identifiers were checked
  against the public [PSL1GHT libio exports](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libio/exports.h).
- SPURS event identifiers follow the [PSL1GHT SPURS exports](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libspurs/exports.h).
  A web search also returned a snippet containing a prototype from RPCS3.
  No source was copied. Do not label the implementation as independently audited.
  The NOVA group owns a single PPU wait slot per attached flag. The high
  halfword of the first guest word carries the event bits. Direction, clear
  and wait encodings, error returns and the guest layout are experimental.
  TestSpursEvents covers synthetic signals and cooperative scheduling. Full
  LV2 queue delivery, SPU task wakeups and hardware equivalence remain unverified.
- Queue and task dispatch use the [public SPURS export list](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libspurs/exports.h).
  TestSpursQueue and TestSpursExecution use generated memory and ELF32 SPU
  programs. Tagged group addresses and queue mode 3 were observed during
  local BCES00510 execution. The guest queue header, mode bits, argument
  registers and task lifecycle are NOVA experiments. No hardware comparison,
  complete SPURS task runtime or task context switching is claimed.
- TTY output and lightweight mutex dispatch use public [TTY declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/tty.h)
  and [LV2 exports](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/liblv2/exports.h).
  Module tracing is opt-in. Keep guest diagnostics local.
