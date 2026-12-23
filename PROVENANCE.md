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

## Virtual profile string HLE

The independent black-box `sysutil_profile` test binds the import, executes
original guest PPU instructions, and checks termination and buffer guards.
The implementation used only the
[public PSL1GHT system parameter declarations](https://github.com/ps3dev/PSL1GHT/blob/8dbf1bf917e7/ppu/include/sysutil/sysutil.h)
and [export table](https://github.com/ps3dev/PSL1GHT/blob/8dbf1bf917e7/ppu/sprx/libsysutil/exports.h),
not a third-party emulator implementation. For the console nickname (0x113)
and current username (0x131), NOVA supplies fixed offline names in the
declared 128- and 64-byte buffers respectively. No host account or computer
name is consulted. Only these exact documented capacities are supported.
Rejecting other sizes/IDs and inaccessible pointers without partial writes
uses NOVA's existing sysutil validation status; it is not evidence of
firmware behavior for undocumented sizes or exact error-code precedence.

## Exact linear texture reuse

The texture method fields follow PSL1GHT's [NV40 declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/nv40.h).
NOVA compares visible guest bytes after translating the current mappings;
there is no page-generation heuristic or hash. Sampled images are reused
only for the same immutable decoded snapshot after the previous Vulkan
[submission has finished](https://docs.vulkan.org/refpages/latest/refpages/source/vkWaitForFences.html).
The memo holds one linear texture per context, up to 16 MiB of texels.
A sparse update may use one [tightly packed Vulkan copy rectangle](https://docs.vulkan.org/refpages/latest/refpages/source/VkBufferImageCopy.html)
covering at most one quarter of the texture, and only when the sampled image
still holds its exact predecessor. Dense changes or a replaced image use
a full refresh. Untouched image contents and GPU synchronization are checked
with Vulkan validation, nonzero and multi-row patches, and intervening draws.
The original synthetic test checks CPU writes, RSX clear, inline writes,
render-to-texture, remap, and changed IO backing before the next draw.

## Open frame pacing fixture

MakeRSXGuestFixture generates a plain PPC64 ELF with an original 128×72
triangle scene. It uses the public PSL1GHT
[GCM declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/gcm_sys.h),
[RSX methods](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/nv40.h)
and [FIFO conventions](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/librsx/commands_impl.h).
It reuses NOVA's minimal shader instruction shapes and authors its own
vertices and colors. No game content, firmware, or other emulator is an input.
The guest checks pixels and callback counts after flips. Its cooperative
variant waits through the [PSL1GHT timer ABI](https://github.com/ps3dev/PSL1GHT/blob/939fba25e8a3/ppu/include/sys/systime.h)
without an instruction-counted spin. The padded control uses the same
scene and a spin; the immediate control does not model VSYNC pacing.
TestRSXSleepPoll checks VBlank boundaries and callback delivery separately
from host timing or game FPS.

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
TestMixer feeds hand-authored big-endian PCM into NOVA's rings, checking
stereo and 8-channel output, normalization, late-port alignment, and catch-up.
The test captures PCM instead of using a physical sound device.
Audio notifications use the public PSL1GHT [audio exports](https://github.com/ps3dev/PSL1GHT/blob/939fba25e8a3/ppu/sprx/libaudio/exports.h)
and [event queue ABI](https://github.com/ps3dev/PSL1GHT/blob/939fba25e8a3/ppu/include/sys/event_queue.h).
The [SDK register wrapper](https://github.com/ps3dev/PSL1GHT/blob/939fba25e8a3/ppu/include/ppu-lv2.h)
copies the four returned registers to the event structure. NOVA's first
producer is audio; generic LV2 queue creation, event ports and IPC are not
implemented here. Pending wake-ups coalesce and unsubscribe clears them.
Payload values and boundary behavior remain provisional until hardware-tested.
TestAudioNotify uses a deterministic mixer clock and generates a standalone ELF
that waits, wakes and refills PCM through guest instructions on the CLI.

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
  last modification time. TestDiscStream uses an original generated byte
  pattern to check sequential, sparse and EOF reads through LV2 and cellFs.
  The host read cursor preserves stream buffering between adjacent guest reads.
  The LV2 numbers above also document the two-argument path/fd truncate calls.
  NOVA resizes writable virtual files only; the synthetic cache fixture checks
  cursor stability, zero-filled growth, rejected growth and restart persistence.
  The optional `--cache` archive is NOVA-specific.
  The CLI integration test generates an open PPC64 ELF and checks mount,
  LV2 reads and writes, clearing, and persistence across separate launches.
  No commercial game or firmware is required.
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
- Automatic save and load use [PSL1GHT save declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/save.h).
  TestSaveData exercises PPU callbacks, an in-memory round trip, cancellation
  and exit via a bound import. NOVA reserves a 2 KiB callback frame, commits
  files only when the guest reports completion and limits the store to 64 MiB
  per session. No protected files, disk persistence, savedata browser, system
  dialogs, timestamp emulation or real user accounts are implemented here.
- Directory reads follow [sysFS declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/lv2/sysfs.h)
  and [file syscall numbers](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/file.h).
  TestGameBoot uses a generated disc. Sorted directory snapshots, 258-byte
  entries, rejection of unlink on open files and the virtual free-space
  calculation are emulator choices. The mounted disc remains read-only.
- [Audio](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/audio/audio.h),
  [pad](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/io/pad.h),
  [system parameters](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/sysutil.h)
  and [video output](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/video.h)
  use public constants and layouts. The audio clock drains a silent sink.
  XInput pressure conversion and motor output need device testing. The
  virtual console defaults to 720p, English and UTC. NOVA_LANG=ru selects
  Russian for the guest language query.
- [GCM declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/gcm_sys.h)
  and [export identifiers](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libgcm_sys/exports.h)
  informed the RSX interface. A local BCES00510 run requested 76 consecutive
  1 MiB IO mappings followed by a remap with flag 2. TestMapping uses two
  noncontiguous backing allocations, synthetic surfaces and callback timing.
  Local capacity and clock values, pitch classes, tile and Z-cull validation,
  flag interpretation and callback scheduling are provisional. Descriptors
  track guest state only. Color compression, depth rejection, command-buffer
  refill, complete FIFO execution and game presentation remain unimplemented.
  Virtual display events are never a performance measurement.
- The [public NV40 register definitions](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/nv40.h)
  inform the surface register indices, formats and channel selection. The
  test uses a synthetic linear surface and checks unchanged padding. The
  queued flip, user interrupt and initial register writes follow the
  [public RSX FIFO method list](https://www.psdevwiki.com/ps3/RSXFIFOCommands).
  Only the primary head is supported. The flip payload, callback timing
  and register defaults need hardware validation.
  Scanout currently copies linear 32-bit rows on the host CPU. The Vulkan
  diagnostic remains separate. TestMapping checks FIFO submission, pointer
  progression, callback return and rejection of unknown methods.
  On BCES00510 version 01.00 the initial 30-second trace showed repeated
  single-color buffers 0 and 1 after color clears. A flip is evidence of
  command processing only. No images, command dumps or game data are
  included in this repository.
- Guest timer syscall IDs follow the [LV2 table](https://www.psdevwiki.com/ps3/LV2_Functions_and_Syscalls).
  The PPU timer uses a monotonic host deadline. TestPPUThreads verifies
  short waits and overflow. The existing scheduler rejects idle sleeps
  beyond its one-second wait limit.
- Follow-up SPU work used the [binutils instruction table](https://github.com/RTEMS/sourceware-mirror-binutils-gdb/blob/master/include/opcode/spu-insns.h)
  for numeric encodings and [GCC channel definitions](https://github.com/gcc-mirror/gcc/blob/releases/gcc-8/gcc/config/spu/spu_intrinsics.h).
  The integer, interrupt and MFC tests use hand-built instructions. The
  [public export database](https://www.psdevwiki.com/ps3/Ps3.xml) identified
  the gamma setter as 0xc7020f62. A separate documentation search for a
  SPURS context-size API returned a snippet with a task-creation prototype
  from RPCS3. No source was copied. That size API remains unbound.
- TestSpursExecution covers lending an idle worker to a runnable task and
  restoring its original local store, registers and mailbox. NOVA limits
  resident and queued tasks to 256 per scheduler. The policy tag, context
  descriptor, reservation cursors, queue direction and task signal wait
  are experimental inferences from local BCES00510 execution. The special
  task callback is confined to a reserved region of local store. It supports
  a resident queue consumer waiting for a committed element and a provisional
  readiness poll. Poll bits reflect pending tasks and eligible workloads.
  TestSpursQueue checks the transition from empty to ready. There is no
  independent confirmation of general SPURS ABI compatibility.
- The optional NOVA_SPURS_PACE_IDLE experiment schedules one step in eight
  after 4096 steps of a long-lived idle grant. It can affect guest timing.
  Mailbox input, ready tasks, ready jobs and shutdown bypass the throttle.
  Local short runs did not show a consistent advantage. TestSpursExecution
  checks the time slice and mailbox wakeup.
- The [RSX command table](https://www.psdevwiki.com/ps3/RSXFIFOCommands)
  identifies the vertex upload ports. The [NV40 field declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/nv40.h)
  identify the vertex array formats, stride and DMA selector. NOVA uses a
  bounded store of 512 instruction slots and 512 constant vectors as a
  software limit. TestMapping submits synthetic packets, checks incomplete
  updates and exercises F32 and normalized U8 attribute reads. Uploads do
  not execute vertex programs. No game shader or command stream is included.
- An extended local BCES00510 boot reached transform program load (0x1e9c)
  after 73 successful queue pushes. The default 100 million step budget
  stopped earlier in a SPURS wait. These are diagnostics from individual
  runs, not a guarantee of forward progress or rendered frames.
- FIFO call and return encodings follow the command table above. The
  implementation supports one outstanding return address. TestMapping
  covers a stalled semaphore inside a subroutine and rejects nested
  calls, invalid targets and unmatched returns.
- The NV3062 and NV308A subchannel methods follow the RSX command table.
  The [2D context](https://github.com/envytools/envytools/blob/master/rnndb/graph/nv1_ctxobj.xml)
  and [image input](https://github.com/envytools/envytools/blob/master/rnndb/graph/nv1_ifc.xml)
  register descriptions identify 32-bit formats and port ranges. NOVA
  models a linear copy only. TestMapping exercises padding, pitch, repeated
  ports, IO mapping and invalid addresses with synthetic pixels.
- The inline vertex decoder uses the public NV40 field definitions above.
  A local BCES00510 run with a 500 million step budget decoded three vertices
  and stopped before shader execution. All 2486 observed scanouts were
  uniform. The test suite uses independent synthetic inputs. These observations
  do not demonstrate a rendered game frame or establish a frame rate.

## Vulkan graphics and shader translation

The earlier stop before execution was superseded by a local run that
reached the copyright notice. The test observed 938 completed graphics
  submissions and 469 nonuniform flips, then stopped on the audio capability
  query. These counts are specific to this run. A flip may repeat an image.

- Register bit positions and ALU opcode numbers were checked against
  Mesa's public [NV40 vertex fields](https://github.com/chaotic-cx/mesa-mirror/blob/main/src/gallium/drivers/nouveau/nv30/nv40_vertprog.h)
  and [NVFX shader fields](https://github.com/chaotic-cx/mesa-mirror/blob/main/src/gallium/drivers/nouveau/nv30/nvfx_shader.h).
  The [PSL1GHT texture definitions](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/gcm_sys.h)
  identify linear formats and component remapping. The high-level
  [shader overview](https://rcebits.com/ps3emu/shaders.html) describes the
  separate program stages. No emulator source or binaries were used for this change.
- The emitter targets [SPIR-V 1.0](https://registry.khronos.org/SPIR-V/specs/unified1/SPIRV.html).
  See the Vulkan [render pass](https://docs.vulkan.org/spec/latest/chapters/renderpass.html)
  and [image copy](https://docs.vulkan.org/spec/latest/chapters/copies.html) rules.
  TestRSXPipeline constructs its own instructions, colors and triangles.
  No game microcode, texture data, local profiles or captures are shipped.
- This subset uses straight-line vector operations, separate temporary
  banks, half precision rounding, one 2D sampler, a single RGBA target
  and synchronous readback. It does not model general control flow,
  register aliasing, depth, stencil, mip chains or arbitrary render states.

## Dialog and audio output

- The [public NID table](https://www.psdevwiki.com/ps3/Ps3.xml) identifies
  0xc01b4e7c as cellAudioOutGetSoundAvailability and 0x7603d3db as
  cellMsgDialogOpen2. This corrects the earlier diagnosis. Local guest calls
  requested coding types 0, 1 and 6 at rate flag 4 and accepted LPCM stereo.
  The configuration fields are provisional. TestAudioOut uses synthetic
  samples and an in-memory sink. Windows playback follows the
  [WaveOut contract](https://learn.microsoft.com/en-us/windows/win32/api/mmeapi/nf-mmeapi-waveoutwrite).
- [Dialog flags and button values](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/msg.h),
  [game content errors](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/game.h)
  and [export declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libsysutil/exports.h)
  informed the dialog state machine. TestDialogs supplies synthetic user input.
  No game message, audio or other runtime payload is committed.
- Indexed floating transfers follow the [IBM Power instruction reference](https://www.ibm.com/docs/en/aix/7.1.0?topic=is-lfdux-load-floating-point-double-update-indexed-instruction).
  Tests exercise synthetic instruction words and guest memory.
- The offline trophy service uses [public declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/trophy.h)
  and the [export list](https://www.psdevwiki.com/ps3/Ps3.xml). The parser
  accepts plain version 1 containers only. Tests construct their own data.
  A local disc was used to check metadata parsing and boot progress.
- Vector opcode numbers were checked against the public
  [LLVM PowerPC AltiVec table](https://github.com/llvm/llvm-project/blob/main/llvm/lib/Target/PowerPC/PPCInstrAltivec.td).
  TestPPUVector covers integer and float lane operations, CR6 and aliasing.
  Reciprocal estimates use host floating-point operations. Their exact
  rounding and NaN payloads have not been compared with Cell hardware.
- A search for SPURS flag documentation also surfaced RPCS3 snippets
  about flag modes and a function signature. Those snippets were not
  used to change flag modes or implement the scheduling policy.
  The policy is a Nova scheduling heuristic tested with synthetic tasks.
  The mutex checks follow Nova's own thread IDs and object layout.
- The [public import table](https://www.psdevwiki.com/ps3/VSH_Imports)
  identifies cellSpursBarrierInitialize. Its shared header is experimental.
  TestSpursExecution checks visibility through MFC, alignment, bounds and
  invalid ownership. This does not establish full barrier ABI compatibility.
  TestVirtualMemory exercises split DMA with synthetic reversed mappings,
  gaps and a read-only second mapping.
- Save list and fixed callbacks follow the public [PSL1GHT save interface](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/save.h)
  and the [export list](https://www.psdevwiki.com/ps3/Ps3.xml).
  The list tests supply a deterministic host picker with synthetic slots.
  The Windows picker asks the user before deleting any session record.

## Memory-backed RSX vertex batches

Packet layout and attribute/index encodings follow the public
[PSL1GHT NV40 register table](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/nv40.h)
and the packet sequences emitted by
[PSL1GHT's draw commands](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/librsx/commands_impl.h).
TestRSXBatches submits original FIFO packets, checks errors and rollback on
an unmapped second index page, and reads back four draws and a degenerate
triangle through a guest flip. Coverage is limited to the existing triangle
pipeline with F32/U8 inputs. Encountered restart markers and unsupported
frequency modes are rejected. No commercial game or firmware was used for
these tests; a pass does not establish game compatibility.

The partial-color-transfer path follows the Vulkan specification for
[buffer/image copy regions](https://docs.vulkan.org/refpages/latest/refpages/source/VkBufferImageCopy.html).
The software tests compare packed/scissored draws, guest memory outside
the scissor, and guest flips. Viewport and scissor are dynamic Vulkan
pipeline state; a different rectangle alone does not need a new pipeline.

## Linear Z24S8 on Vulkan

The [PSL1GHT NV40 table](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/nv40.h)
identifies depth attachment and clear registers, comparison values and write
enable. Depth-only transfers follow the
[Vulkan depth/stencil copy representation](https://docs.vulkan.org/spec/latest/chapters/copies.html).
TestRSXBatches submits original FIFO packets and checks depth ordering,
read-only depth, render-state transitions, stencil preservation, scissor,
row padding, and rejected formats. Only uncompressed, single-sampled local
Z24S8 is supported; stencil testing, polygon offset, Z16, and non-local or
compressed depth targets are outside the implemented path.

## System utility callback dispatch

The four-slot ordering and signatures come from the public
[PSL1GHT sysutil interface](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/sysutil.h).
Dialog flags, argument types, and export identifiers are from the
[dialog header](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/msg.h)
and [export table](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libsysutil/exports.h).
The guest function frame uses a PPC64 back chain and TOC register as
described by the [PPC64 ELF ABI](https://refspecs.linuxfoundation.org/ELF/ppc64/PPC-elf64abi-1.9.html).
The continuation state and policy of deferring reentrant polls to the
outer dispatch are NOVA implementations, tested using an original
guest program. The test checks a dialog reply followed by two events
through two slots, missing slots, callback ordering, nested polls, and
the final guest stack, TOC and return value. It does not validate the
dialog appearance or prove that a commercial title reaches its menu.

## Native PPU blocks with imports

The emitter still implements only the existing addi/addis/ori subset and
a CTR-controlled backward edge. Linux x86-64 register selection follows
the [System V AMD64 ABI](https://gitlab.com/x86-psABIs/x86-64-ABI);
Windows retains its corresponding native calling convention. The
allocation goes from writable to executable/read-only, using
[mprotect](https://man7.org/linux/man-pages/man2/mprotect.2.html) or
[VirtualProtect](https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-virtualprotect).
The emulator bounds code generation by its own import map and does not
batch across active service checkpoints. Differential tests compare a
synthetic reference interpreter, a deliberately valid-looking HLE stub,
modified guest code and exact display poll counts. This is neither an
independent Cell conformance test nor a performance claim for a game.

## MFC list DMA

List layout, small-transfer alignment, stall-and-notify and tag-status
channels follow [Cell Broadband Engine Architecture 1.02, §7.4 and §9.3](https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf#page=63).
TestMFCLists generates its own SPU channel instructions, descriptors and
RAM. It checks the low LS alignment, skipped zero-size elements, repeated
stalls, live descriptor updates on resume, per-tag query visibility, a
masked stall event, and reservation invalidation on PUTL.
NOVA still completes runnable transfers synchronously. It supports up to
one suspended list per tag, with up to 16 suspended commands overall.
Conflicting fenced commands behind a stalled list are explicitly rejected.
The MFC queue-available event follows IBM CBEA
[§9.12.3](https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf#page=165)
and the [event masks in the Cell C/C++ extensions](https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/Language_Extensions_for_CBEA_2.5.pdf#page=96).
TestSpursMfcQueueWake generates an original ELF32 SPU task and submits it via
[SPURS CreateTask2/JoinTask2](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libspurs/exports.h).
It checks Qv only when the modeled list queue crosses
from full to available, together with the tag result and ordered DMA data.
TestSpursMfcTagEvent checks the independent response channel and event latch
described by IBM CBEA [§9.12.1](https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf#page=163).
Its own SPU ELF reads tag status before event acknowledgment, then reverses
the order and checks that acknowledging Tg does not clear a list notification.
This does not model host parallel execution, class scheduling, or full MFC
queue arbitration.

## Open menu integration fixture

The original PPC64 ELF fixture uses the public
[PSL1GHT message dialog](https://github.com/ps3dev/PSL1GHT/blob/939fba25e8a3/ppu/include/sysutil/msg.h),
[Sysutil callback](https://github.com/ps3dev/PSL1GHT/blob/939fba25e8a3/ppu/include/sysutil/sysutil.h),
and [digital pad](https://github.com/ps3dev/PSL1GHT/blob/939fba25e8a3/ppu/include/io/pad.h)
interfaces. A guest-issued close produces the targeted `NONE` callback,
not an emulated OK click. The guest checks begin/reply/end order and
callback data, then looks for a real digital edge via `cellPadGetData`.
Explicit CLI pad replay substitutes only port sampling, not dialog,
controller report generation or GPU results. The fixture uses the same
original test triangle as the pacing fixture, with distinct readback
colors before and after Cross. Circle is a negative control. No window,
game data, or game FPS is verified by this test.

## MPEG-2 program-stream demultiplexing

`MpegProgramStream` implements an original subset of [ITU-T H.222.0 v9
§2.4.3.6–7 and §2.5.3](https://www.itu.int/rec/dologin_pub.asp?id=T-REC-H.222.0-202308-S%21%21PDF-E&lang=e&type=items#page=90):
it reads pack framing and returns bounded video PES payloads with optional
raw 33-bit PTS/DTS. It skips non-video packets by length, does not scan
inside payload data, and rejects unsupported MPEG-1 syntax, conditional-access
packets, scrambled video PES, and incomplete headers or payloads. This is
not PAMF parsing, access-unit assembly, a decoder, or a guest `cellVdec`
implementation. TestMpegProgramStream reads its own synthetic PS file with
guest PPC64 file syscalls on `/dev_bdvd`; the host parser consumes those bytes.

The optional `-DNOVA_FFMPEG_TESTS=ON` test uses an installed [FFmpeg](https://ffmpeg.org/ffmpeg-formats.html#mpeg_002c-vcd_002c-vob_002c-dvd_002c-svcd)
executable to generate an original video pattern and compare elementary
stream bytes with a second demuxer. No FFmpeg code or binaries are copied,
linked, or distributed; the normal build and tests do not require it.
Its own build's terms are described on [FFmpeg's licensing page](https://ffmpeg.org/legal.html).

## MPEG-2 access-unit assembly

`Mpeg2AccessUnits` collects H.262 picture units for the selected video ID.
[ITU-T H.262 §6.2](https://www.itu.int/rec/dologin_pub.asp?id=T-REC-H.262-200002-S%21%21PDF-E&lang=e&type=items#page=40)
defines the elementary start codes;
[ITU-T H.222.0](https://www.itu.int/rec/dologin_pub.asp?id=T-REC-H.222.0-202308-S%21%21PDF-E&lang=e&type=items#page=26)
defines the unit boundary and
[which picture owns the PES timestamps](https://www.itu.int/rec/dologin_pub.asp?id=T-REC-H.222.0-202308-S%21%21PDF-E&lang=e&type=items#page=66).
Sequence/GOP headers stay with the following picture. Start codes and
clocks can cross PES boundaries; timestamps are not guessed or reused.
This is a bounded assembler, not a compressed-slice validator, presentation
reorderer, decoder or guest Vdec implementation.

The existing opt-in FFmpeg reference test also requires `ffprobe`.
It checks every access-unit size against the independently parsed elementary
stream, then decodes the original program stream and NOVA's reassembled
stream with the external FFmpeg executable and compares the full YUV420p
output. Neither executable is used by the normal emulator runtime.

## SPU inbound mailbox

Mailbox availability (Mb) follows [IBM CBEA §9.12.4](https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf#page=166).
TestSpursMailboxEvent creates its own SPU ELF and sends words from PPU
instructions through [PSL1GHT's LV2 mailbox ABI](https://github.com/ps3dev/PSL1GHT/blob/939fba25e8a3/ppu/include/sys/spu.h).
It checks cooperative wakeup on the first write and after a drain,
no duplicate event while the mailbox remains nonempty, FIFO order,
and a masked event that remains pending until acknowledged.
This does not change the cooperative scheduler or add host threads.

## Single-sided stencil

The [PSL1GHT RSX command interface](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/librsx/commands_impl.h)
distinguishes standard stencil state at 0x0328–0x0344 from the second side.
The operations and compare masks follow the
[Vulkan per-face stencil state](https://docs.vulkan.org/refpages/latest/refpages/source/VkStencilOpState.html)
and its separate aspect transfer rules. TestRSXBatches sends original
commands and reads back color plus the two guest Z24S8 fields after
masked replacement, stencil fail, depth fail and an odd-size scissor.
The same path now accepts the second stencil bank (0x0348–0x0364) when the
guest explicitly sets CW/CCW. The PSL1GHT public functions, not the opposite
front/back labels in its generated NV40 header, identify the two banks.
An open FIFO program checks opposite triangle windings in one draw, both guest
front-face values, a negative viewport scale, back-only writes and independent
depth-fail operations. Existing scissor and Z24S8 readback semantics are shared;
MSAA and compressed depth surfaces remain unsupported.

## Controller reconnect reporting

Controller bit fields and packet layout follow the
[PSL1GHT pad header](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/io/pad.h)
and [function export table](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libio/exports.h).
NOVA reports one assignment-change notification per observed connection
transition. An observed reconnect invalidates the previous packet, even
when the connected sample matches the pre-disconnect state. TestPad feeds
its own controller states through the normal guest reporting code,
including Down/Cross from a real PPU import call, analog axes, pressure
mode, invalid buffers and lifecycle resets. Host XInput and foreground
keyboard paths remain the production sources. The test does not read
a physical controller or validate a commercial game's menu.

The dialog now produces the draw lifecycle events declared in the public
[sysutil header](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysutil/sysutil.h).
NOVA's bounded ordering policy is draw begin, optional dialog reply, and
draw end. The guest integration test opens the dialog through its HLE
export, rather than preparing the lifecycle notifications in the test.
Abort pairs the events without delivering a reply. This observed NOVA
ordering is not an independent comparison with PS3 hardware.

### RSX blend equations (open FIFO fixture)

The public PSL1GHT [command writer](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/librsx/commands_impl.h)
and [GCM constants](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/gcm_sys.h)
specify the packing and values for independent RGB/alpha equations. Implemented
the five ordinary equations with native [Vulkan blend operations](https://docs.vulkan.org/refpages/latest/refpages/source/VkBlendOp.html)
on the existing linear ARGB8 target. The synthetic FIFO test checks guest-memory
and scanout bytes, including subtraction order, clamping, MIN/MAX with zero
factors, scissor boundaries, and pipeline reuse. RSX-specific signed equations
are not approximated. This is a rendering correctness check, not a commercial
title or gameplay performance result.

### RSX linear 16-bit textures (generated color samples)

Format IDs/linear layout are from the public [PSL1GHT GCM declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/gcm_sys.h);
the big-endian channel packing agrees with the [PS3 Autotests texture generator](https://github.com/RPCS3/ps3autotests/blob/master/tests/rsx/texture_formats/Texture_Generate.py).
No test image or guest program was copied. Linear 2D single-level A1R5G5B5,
A4R4G4B4, and R5G6B5 unpack to UNORM RGBA8 before sampling, respecting
channel remaps and guest pitch. The handwritten FIFO fixture verifies exact
guest render-target bytes, two backing locations, a split IO mapping, padding,
sparse refresh and invalid pitch. This does not implement compression, mipmaps,
swizzled storage, or establish game compatibility/performance.

### Optional host MPEG-2 picture decoder
The separately enabled host MPEG-2/AVC picture adapter uses the public
[FFmpeg send/receive API](https://ffmpeg.org/doxygen/7.1/group__lavc__encdec.html)
through locally installed libavcodec/libavutil. Packed ARGB/RGBA use the
[libswscale color conversion API](https://ffmpeg.org/doxygen/7.1/group__libsws.html).
No FFmpeg sources or binaries
are included. The generated input and comparison procedure, build flags,
licensing caveat and scope (not guest cellVdec) are documented in
[the host decoder note](docs/mpeg2-host-decode.md).

### RSX linear DXT1 / BC1 RGBA (generated blocks)

The public [PSL1GHT GCM declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/gcm_sys.h)
describe DXT1 as eight-byte 4×4 blocks. Block fields, little-endian endpoints,
selector order, RGB interpolation, and punch-through alpha follow sections
18.1–18.2 of the [Khronos Data Format Specification](https://registry.khronos.org/DataFormat/specs/1.4/dataformat.1.4.inline.html#S3TC).
The linear decoder reads a pitch in bytes per block row, bounds guest access
before upload, and clips partial edge blocks. Only RGBA8 pixels go to Vulkan.
A generated 9×6 FIFO draw covers two palettes, padding, discontinuous IO
pages, disappearance of a mapped page, and an eight-byte visible edge refresh.
With Vulkan and FFmpeg tests enabled, the same guest blocks are written into
an unpadded DDS fixture and decoded independently: all 216 RGBA bytes must
match the guest color target. No third-party texture data was included.
This does not establish support for swizzled or mipmapped compressed surfaces,
native BC sampling, or any commercial game.

### RSX linear DXT23/BC2 and DXT45/BC3 alpha blocks

The sixteen-byte compressed formats listed by
[PSL1GHT](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/gcm_sys.h)
use the explicit and interpolated alpha schemes of the
[Khronos Data Format Specification, sections 18.3–18.4](https://registry.khronos.org/DataFormat/specs/1.4/dataformat.1.4.inline.html).
Both use four color entries irrespective of RGB endpoint order. Synthetic mapped
guest blocks exercise all 16 explicit alpha levels and all eight indices in
both BC3 endpoint modes, including indices spanning bytes. Optional external
FFmpeg tests compare all 128 guest RGBA bytes per format. Only linear 2D,
single-level textures are covered; no proprietary asset or game FPS is involved.

### RSX two-dimensional swizzled A8R8G8B8

The open [PSL1GHT texture descriptor](https://bucanero.github.io/PSL1GHT/struct__gcmTexture.html)
distinguishes linear and swizzled storage. The X-first 2D Morton layout on
power-of-two extents can also be checked against the independently published
[PS3 texture converter](https://github.com/316austin316/CTXR-Converter/blob/main/ps3_ctxr_module.py).
Only a single-level, zero-pitch, normalized 2D A8R8G8B8 descriptor is newly
accepted. The decoder walks mapped guest bytes and returns logical rows to
the existing validated cache. Open FIFO cases check both rectangle orientations,
both singleton axes, separate IO backing, 4 KiB boundaries, sparse changes and
rejection of NPOT swizzles. A second independent fixture writes 128×32 in
recursive quadrant order and compares every pixel. No external texture data,
commercial executable, or performance/compatibility claim is involved.

### RSX planar convex QUADS and QUAD_STRIP

Mode values are from [PSL1GHT GCM](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/gcm_sys.h).
Independent quadruples and successive pairs follow the documented
[primitive vertex order](https://learn.microsoft.com/en-us/windows/win32/opengl/glbegin).
The Vulkan renderer emits six host-native 16-bit triangle indices per complete
quad, draws from the original vertex stream, and ignores incomplete tails.
Open guest FIFO tests cover separate quads across packet boundaries, an indexed
strip with shuffled vertex addresses, overlap-sensitive color blending, and all
64 distinct texels of a textured quad. The largest allowed input and final
index are checked without GPU-specific assumptions. This is not an assertion
of RSX-specific diagonal choice for nonplanar quads, flat shading or game FPS.

### Optional SDL2 audio output
The optional SDL2 sink uses the public queue/device API without shipping SDL.
[Build options, synthetic PCM verification and source links](docs/sdl-audio.md).

### RSX VP/FP vector dot and distance

Instruction numbers follow the public Mesa Nouveau
[NVFX shader fields](https://github.com/chaotic-cx/mesa-mirror/blob/main/src/gallium/drivers/nouveau/nv30/nvfx_shader.h).
The operations follow [NV_vertex_program](https://registry.khronos.org/OpenGL/extensions/NV/NV_vertex_program.txt),
[NV_vertex_program1_1](https://registry.khronos.org/OpenGL/extensions/NV/NV_vertex_program1_1.txt)
and [NV_fragment_program](https://registry.khronos.org/OpenGL/extensions/NV/NV_fragment_program.txt).
DP3 lowers to a true 3-component SPIR-V dot. VP DPH adds source 1 W to that
dot; VP and FP DST build a vector of 1, Y product, source 0 Z and source 1 W.
Handwritten guest FIFO programs send results through an actual Vulkan color
target and compare every ARGB8 pixel, including ignored NaN components and
a distinct DP4 control. No branch, predication, or game-performance claim.

### RSX per-component comparison instructions

The two opcode maps for SLT, SGE, SLE, SGT, SNE and SEQ follow the public
[Mesa NVFX shader fields](https://github.com/chaotic-cx/mesa-mirror/blob/main/src/gallium/drivers/nouveau/nv30/nvfx_shader.h).
The comparison rules (including the vertex/fragment difference on NaN) follow
[NVIDIA's NV_vertex_program2 specification](https://registry.khronos.org/OpenGL/extensions/NV/NV_vertex_program2.txt)
and [NV_fragment_program](https://registry.khronos.org/OpenGL/extensions/NV/NV_fragment_program.txt).
SPIR-V produces a numeric 0/1 per lane for ordered inputs. For unordered
inputs the fragment comparisons are false except SNE, while the vertex form
propagates a quiet NaN. A nested guest VP comparison → varying → FP SNE
checks this distinction without depending on NaN-to-UNORM conversion. Other
FIFO fixtures check all twelve opcode encodings and signed-zero equality.
These checks do not implement predicated execution or measure any title.

### RSX alpha test on the linear ARGB8 render target

Method order/encoding follows the public [PSL1GHT command writer](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/librsx/commands_impl.h).
Nouveau's [NV30/NV40 depth-stencil-alpha state](https://github.com/chaotic-cx/mesa-mirror/blob/main/src/gallium/drivers/nouveau/nv30/nv30_state.c)
uses an unsigned-byte reference. Fixed target quantization and the eight
comparisons follow [OpenGL 2.0 section 4.1.4](https://registry.khronos.org/OpenGL/specs/gl/glspec20.pdf).
The fragment epilogue normalizes/clamps the incoming alpha to the ARGB8 range,
compares rounded values against a Vulkan push constant and discards failing
fragments before attachment updates. Changing only the reference does not
generate new shader code. Guest color/depth/stencil readbacks cover all eight
tests, disabled state, fractional rounding and out-of-range rejection. Other
render-target formats are not inferred; this is not a gameplay result.

### Unprotected PAMF video and stereo LPCM input
The 0041 envelope (2048-byte size units, nested groups, stream coding/ID,
entry-table extents) was independently implemented from the public
[layout declarations](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/Modules/cellPamf.h)
and verified using solely synthetic MPEG-2/AVC clips muxed by the separately
installed [PAMFtool v1.6.0](https://github.com/ravenDS/PAMFtool/releases/tag/v1.6.0).
The external GPLv3 program is not linked, bundled or copied. The limited stereo
LPCM (16-bit, 48 kHz) path was checked on newly generated, different left/right
tones in a two-track PAMF, comparing every sample to its source WAV.

### RSX bounded per-stage SPIR-V reuse

The RSX draw path still fetches guest fragment instructions and inline constants
through the current mapping every draw. A one-entry-per-stage context cache
checks exact input bytes: committed vertex words, valid bits, start, constants,
viewport, fragment words/literals, color export, and active alpha-test function.
Only a changed stage is translated. Its interface with the other stage is checked
before publishing the pair. This is separate from the Vulkan pipeline cache.
Guest FIFO tests change FP literals, VP constants, complete/incomplete instruction
uploads, viewport and alpha state; invalid mappings and a mismatched varying
must not hit or poison the cache. Pixels are compared in guest memory.

Optional `rsx_batches_tests --bench-shader-cache` compares the actual uncached
and cached CPU shader-preparation paths for 2,000 calls per sample, eleven
alternating pairs after warmup, with matching SPIR-V. On the test machine:
stable one-/25-instruction FP: 3.05→0.47 and 7.26→1.38 ms; changing only FP:
2.57→1.41 and 6.43→5.01 ms. Changing FP plus VP viewport on *every* lookup is
a negative control: 3.54→4.26 and 5.66→6.21 ms. These synthetic costs exclude
Vulkan submission and display and do not predict game FPS. The cache is not
persistent and does not claim asynchronous shader compilation.

### RSX memory-backed half-float vertex arrays

The open NV30/40 [vertex register format](https://github.com/envytools/envytools/blob/master/rnndb/graph/nv30-40_3d.xml)
uses the [NV vertex type enumeration](https://github.com/envytools/envytools/blob/master/rnndb/graph/nv_3ddefs.xml);
Mesa's [NV30 vertex format table](https://github.com/chaotic-cx/mesa-mirror/blob/main/src/gallium/drivers/nouveau/nv30/nv30_format.c)
maps the half-float array type. Type 3 is now read as guest big-endian
IEEE binary16 components and widened to binary32; missing components retain
the existing (0,0,0,1) convention. All 65,536 half values are compared
with a numeric ldexp oracle or checked for NaN class/sign. A mapped array
crossing nonadjacent IO pages and an open 8×8 draw with separately backed
half XY and RGB attributes exercise the actual frontend/Vulkan path.
Immediate FIFO half packing, other vertex formats and gameplay FPS are not claimed.
A Windows GTX 1650 diagnostic observed 0xff407fff for green 1/2 on all 64
pixels for F16, F32, mixed-position/color inputs and a literal fragment.
Mesa lavapipe observed 0xff4080ff; both observed 0xff4060ff for green 3/8.
The [Vulkan fixed-point conversion rules](https://docs.vulkan.org/spec/latest/chapters/fundamentals.html#fundamentals-fpfixedconv)
do not mandate one winner at 127.5. The tie check requires pixel-for-pixel
F16/F32 equality and permits only those two whole ARGB words. Non-tie and
endpoint draws require exact colors, independently of this check. These are
host Vulkan observations, not a measurement of PS3 hardware rounding.

Fragment texture instructions can use up to two simultaneous arbitrary guest samplers
(0–15) per program, including multiple reads of the same unit. Register banks follow the
public [PSL1GHT NV40 definitions](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/nv40.h)
and [texture command emission](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/librsx/commands_impl.h).
A synthetic guest test switches between units 7 and 15 with unit 0 disabled
and checks local RGB565 versus mapped ARGB8 pixels and independent pitches.
The guest texture-pair test combines both samples in one draw with MUL and
asymmetric DST, reverses the logical binding order, checks identical-frame
reuse and a four-byte patch on only one image. A third simultaneous unit is
explicitly rejected. Descriptor layout, updates, lifetime and layout transitions
follow the [Khronos Vulkan specification](https://docs.vulkan.org/spec/latest/chapters/descriptorsets.html).


### Windows cooperative waits

A private thread-owned [Windows waitable timer](https://learn.microsoft.com/windows/win32/api/synchapi/nf-synchapi-createwaitabletimerexw)
uses a [relative due time](https://learn.microsoft.com/windows/win32/api/synchapi/nf-synchapi-setwaitabletimer).
Older hosts, API failure, and the process-local `NOVA_WIN_TIMER=standard`
setting use the standard sleep path instead. Neither path changes the system
timer resolution. The normal and fallback tests check that a guest delay
does not finish early or duplicate a pending display callback.
The handle-lifetime test retires 48 separate host scheduling threads.

### Guest PAMF extent queries
The module ID 0x12 is documented by [PSL1GHT](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sysmodule/sysmodule.h).
The metadata-query names and NIDs are also recorded in the open
[ps3ida module catalog](https://github.com/kakaroto/ps3ida/blob/master/ps3.xml).
The public [RPCS3 cellPamf module](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/Modules/cellPamf.cpp)
and its [error declarations](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/Modules/cellPamf.h)
were consulted for call signatures, optional outputs and return values. The
0041 prefix reader, guest memory scatter-write preflight, and guest ELF tests
are independently implemented; no third-party implementation is bundled.

The PAMF filter descriptor layout and type/channel mapping use the same public
module declarations and ps3ida NID catalog above. The descriptor is tested on
independently generated video and LPCM PES, with no third-party source copied.

Guest track-reader signatures and the 128-byte guest object layout are based
on the published RPCS3 declarations and the ps3ida identifiers linked above.
Only the tested one-group open subset is supported; fixture code is original.

AVC timestamp association follows ITU-T H.222.0 section 2.4.3.7 (first AVC
access unit commencing in a PES), cross-checked against external FFprobe on
generated multiplexed and split-boundary input, never a game file.

Guest stream-info descriptors follow the publicly declared CellPamfAvcInfo,
CellPamfM2vInfo and CellPamfLpcmInfo fields and enums in the module references
above. Profile, level and visible dimensions were independently checked by
FFprobe of each original generated elementary stream. No codec library source
or third-party ABI implementation is included.

## Face culling

[PSL1GHT's public method definitions](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/nv40.h)
specify CULL_FACE, FRONT_FACE and CULL_FACE_ENABLE, together with the three
guest face selections. Vulkan applies these to the actual primitives after
guest viewport transformation; see [polygon facing and culling](https://docs.vulkan.org/spec/latest/chapters/primsrast.html).
The open guest test checks opposite windings in one draw, both orientations,
reflected Y, disabled/FRONT/BACK/FRONT_AND_BACK modes and color/stencil
preservation on rejected fragments. Enabled culling needs explicit face state.

## Mapped main-memory color attachment

[PSL1GHT SetSurface](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/librsx/commands_impl.h)
and its [GCM location definitions](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/rsx/gcm_sys.h)
specify a host-buffer DMA object, offset and pitch independently for each color
attachment. The mapped path handles one linear ARGB8 attachment in ordinary PPU
RAM, optionally alongside uncompressed local Z24S8. Tiling and MSAA are excluded. Clears and draws preflight every
visible read/write span, preserving row gaps and guest reservation invalidations.
A generated FIFO case clears, draws and samples back across physically separated
IO pages. Missing/read-only pages are rejected before any color or reservation
changes; no private images, software, or console traces are used.
When local depth/stencil is active, the scissored physical rows are checked
against all mapped color spans before either attachment can change. Tests cover
equal offsets on distinct backing, disjoint rows interleaved in one physical
page, depth rejection/pass and physical color/depth alias refusal for clear
and draw, without invalidating the old reservation on refusal.

## Vulkan binding reuse

After the previous draw's fence completes, a device thread can reuse its
descriptor pool/set and active sampler per physical slot. Image-view replacement,
sampler parameters or the active binding count force a rewrite even if a driver
recycles a handle; modified texels do not change descriptor identity. Lifetime
and update restrictions follow [vkUpdateDescriptorSets](https://docs.vulkan.org/refpages/latest/refpages/source/vkUpdateDescriptorSets.html).
The open test changes U addressing between repeat and clamp, mutates an actual
texel and replaces the image extent from a different guest. The synthetic
`rsx_texture_reuse_tests --bench-bindings` checks the pixels before/after 160
already-warm draws and reports exact object/update counts and elapsed time. It
does not measure emulated game frame rate.
On Linux x86-64/Mesa lavapipe in one Release workspace, 17 alternating A/B pairs
of that 32×16 scene (timing without validation, correctness run separately with
Khronos validation) gave medians of 13.0252 vs 11.8319 ms per 160 draws; the
new path won 14 pairs. The old path allocated 160 sets/160 samplers and made
320 descriptor writes after warm-up in every series, versus zero of each.

## ARGB8 blend factors

The public [NV30/40 register map](https://github.com/envytools/envytools/blob/master/rnndb/graph/nv30-40_3d.xml)
defines the B/G/R/A bit order of BLEND_COLOR; PSL1GHT's SetBlendColor emits
both color words. Only the first word applies to our 8-bit attachment path.
Constant color/alpha (and their complements), destination color and its
complement, and saturating source alpha follow the
[Vulkan blend-factor equations](https://docs.vulkan.org/spec/latest/chapters/framebuffer.html).
Changing blend constants is dynamic and does not become a pipeline-key
component. A scissored unprotected FIFO case checks ten exact ARGB results,
including both sides of the saturate minimum and alpha's special factor of one.

## Vertex scalar reciprocal

The homebrew [PSL1GHT cgcomp emitter](https://github.com/ps3dev/PSL1GHT/blob/f649a08f/tools/cgcomp/source/compilervp.cpp)
and its [RSX fields](https://github.com/ps3dev/PSL1GHT/blob/f649a08f/tools/cgcomp/include/nv40_vertprog.h)
specify the scalar opcode, source slot 2, mask, result and six-bit temp (including
the no-temp sentinel). [NV_vertex_program](https://registry.khronos.org/OpenGL/extensions/NV/NV_vertex_program.txt)
specifies replicated reciprocal and the signed zero/infinity results. The
translator handles those exceptional inputs explicitly instead of depending on
a Vulkan driver's divide-by-zero behavior. Guest tests exercise swizzle, masked
output, upper-bank temp 37, sign classification and NaN. Scalar/vector co-issue,
predication, other scalar opcodes and branching are not claimed by this test.

RCC follows the exact magnitude limits and signed-zero rule specified by
[NV_vertex_program1_1](https://registry.khronos.org/OpenGL/extensions/NV/NV_vertex_program1_1.txt).
The two finite limit bit patterns are 0x1F800000 and 0x5F800000. A guest VP
compares its actual result with independent constants for 18 signed inputs,
including zeros, infinities, the exact boundaries and interior/exterior values.
NaN is checked in the fragment stage, not by relying on an RGBA8 NaN conversion.

## Optional XInput stick deadzone

The host policy follows the circular thumbstick deadzone described in
[Microsoft's XInput guide](https://learn.microsoft.com/en-us/windows/win32/xinput/getting-started-with-xinput#dead-zone)
and the left/right recommended thresholds in the public
[XInput header](https://github.com/microsoft/win32metadata/blob/main/generation/WinSDK/RecompiledIdlHeaders/um/Xinput.h).
It is not a PS3 hardware calibration. TestPadDeadzone sends original synthetic
stick values through NOVA's real cellPad reporting and checks the unchanged off
path exhaustively; these tests do not exercise a physical Windows controller.

## Indexed triangle and quad restart

[PSL1GHT restart commands](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/librsx/commands_impl.h)
set an enable and arbitrary restart index. Following [NV_primitive_restart](https://registry.khronos.org/OpenGL/extensions/NV/NV_primitive_restart.txt),
a matching index ends one primitive and starts another; it is not a vertex.
The FIFO retains actual marker positions after successful packet decoding;
ordinary DRAW_ARRAYS and disabled/differently valued sentinels are not split.
Valid strip/fan segments become separate draws within one Vulkan render pass.
Tests check nonconnecting islands, front-face parity, 16/32-bit elements,
missing-page packet atomicity and empty/short segments without a draw-backed
flip. Triangle lists and quad lists/strips also discard incomplete per-segment
groups; generated quad indices retain the original vertex offset and can
still reference vertex 65,535. Their restart case tests two disconnected
regions with additive blending and an unbacked index in each incomplete tail.
Restart on other topologies is still explicitly rejected.

## Fenced command reuse

The synchronous graphics path reuses one command pool, one primary command
buffer and one fence per device thread. It still waits for completion before
guest readback, and resets the pool only with no pending work, as required by
[vkResetCommandPool](https://docs.vulkan.org/refpages/latest/refpages/source/vkResetCommandPool.html)
and [vkResetFences](https://docs.vulkan.org/refpages/latest/refpages/source/vkResetFences.html).
A synthetic test abandons command recording on an unsupported sampler, retries
the unchanged draw with valid state, and verifies the updated texture and all
pixels. This is not asynchronous graphics submission.
In 21 alternating Release A/B pairs (Linux/Mesa lavapipe, no forced validation
in the timed runs), the 160-draw medians were 11.6184 vs 11.6240 ms. Resource
setups fell from 160 to zero, but no end-to-end speedup was established on this
software driver. Correctness and failed-recording recovery were validated
separately with the Khronos validation layer.

## Raw signed-short and byte vertex arrays

The [Envytools vertex buffer type values](https://github.com/envytools/envytools/blob/master/rnndb/graph/nv_3ddefs.xml)
and [Mesa NV30/40 vertex format table](https://github.com/chaotic-cx/mesa-mirror/blob/main/src/gallium/drivers/nouveau/nv30/nv30_format.c)
distinguish signed-short scaled (type 5, 1–4 lanes) and four unsigned-byte
scaled components (type 7) from normalized byte and half-float attributes.
Guest big-endian signed integers and byte lanes widen exactly to float, without
rescaling. Tests exhaust all 65,536 signed values and all 256 byte values; a
padded signed-short position triangle and two attribute forms are compared to
independent constants in the vertex shader so only exact 0/1 colors reach the
RGBA8 target. Immediate-packed forms and other type-7 lane counts are excluded.

## Vertex scalar EX2 and LG2

[PSL1GHT cgcomp instruction codes](https://github.com/ps3dev/PSL1GHT/blob/f649a08f/tools/cgcomp/include/nvfx_shader.h)
identify scalar LG2 (0x0d) and EX2 (0x0e). The standalone instructions consume
the first swizzled source-2 component and replicate the result. The special cases
in [NV_vertex_program2](https://registry.khronos.org/OpenGL/extensions/NV/NV_vertex_program2.txt)
are handled explicitly from the input bits, rather than using a host logarithm
on negative or zero input. Ordinary finite values use the Khronos
[GLSL.std.450](https://registry.khronos.org/SPIR-V/specs/unified1/GLSL.std.450.html)
base-two operations. Open guest shaders test positive and negative finite
answers against intervals on the GPU, as well as both signed zeros, infinities
and NaNs before attachment quantization. These checks are not an exhaustive
precision comparison with an RSX or a claim of bit-identical transcendentals.

## Open guest normalized lighting and scalar RSQ

[PSL1GHT's compiler](https://github.com/ps3dev/PSL1GHT/blob/f649a08f/tools/cgcomp/source/compilervp.cpp)
emits scalar RSQ at opcode 4. Vertex normal normalization uses DP3(N,N),
RSQ, then MUL. Positive, finite values use GLSL.std.450 InverseSqrt.
Exceptional values follow the explicit signed input rules of the
[NV_vertex_program2 RSQ definition](https://registry.khronos.org/OpenGL/extensions/NV/NV_vertex_program2.txt),
rather than silently taking the absolute value as in the older VP1 profile.
These edge rules are not a claim of independent physical-console measurements.

The original PPC64 lighting fixture sends real guest FIFO draws using a
non-unit (3,4,0) normal and two different light directions. The guest checks
three interior and two exterior pixels and one completed flip callback per
frame. The CLI regression runs the ELF with PPU JIT on and off and requires
two draw-backed flips and guest exit 42. No commercial content or game FPS
is involved.

## Independently issued vertex vector/scalar slots

[PSL1GHT's NV40 instruction layout](https://github.com/ps3dev/PSL1GHT/blob/f649a08f/tools/cgcomp/include/nv40_vertprog.h)
documents separate opcode, temp destination and writemask fields, with one
shared result index. NOVA translates both slots before committing independent
writes, including disjoint components of one output or temporary. Overlapping
destination components, ambiguous result selectors, and cross-slot temporary
read/write dependencies still fail explicitly; their hardware ordering is
not inferred. Predication and indexing are still unsupported.

A second original PPC64 lighting ELF encodes the varying initialization MOV
and the independent normalization RSQ in one instruction. The paired and split
programs independently check identical interior and exterior pixel values
under both PPU execution modes. Additional guest FIFO cases cover disjoint
masked writes and explicit rejection of conflicts.


### Rename in writable guest storage

The two pathname arguments and syscall 812 come from PSL1GHT's
[public filesystem declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/file.h);
errors use its [LV2 errno mapping](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/librt/lv2errno.c).
NOVA changes virtual names only within one mounted cache or session game-data
namespace. Its current policy rejects replacing an open destination file.
An original PPC64 guest keeps its source fd across rename and checks the new
name and contents again after restarting from the persisted cache snapshot.

## Optional Linux SDL2 GameController

This backend uses the public [SDL2 controller API](https://wiki.libsdl.org/SDL2/CategoryGameController)
and [virtual joysticks](https://wiki.libsdl.org/SDL2/SDL_JoystickAttachVirtual).
Host instance IDs, not compacting device indices, distinguish hotplug and port
replacement. The CTest creates its own virtual devices and drives an original
PPU import; it skips if a pre-existing physical/virtual controller is present.
No input recordings, device names, USB identifiers or hardware claims are used.

### Open disc startup: typed game parameters

The PSL1GHT [game parameter declarations](https://github.com/ps3dev/PSL1GHT/blob/939fba25e8a3/ppu/include/sysutil/game.h)
and [export list](https://github.com/ps3dev/PSL1GHT/blob/939fba25e8a3/ppu/sprx/libsysgame/exports.h)
identify the guest parameter types, IDs and NIDs. The public [SFO format](https://www.psdevwiki.com/ps3/PARAM.SFO#Internal_Structure)
distinguishes little-endian 32-bit integers and terminated strings. An original
freestanding PPC64 guest uses real module imports to load the game library,
check the open disc, obtain its USRDIR, and read three integers and three
distinct version strings. It is externally compiled and run through the normal
`nova --check` and `nova --boot` CLI on generated SFOs and a **plain ELF**.
Different manifests change the same guest's result. Missing and reserved
integer fields are not returned as zero. Exact guest error values for missing
fields have not been verified on a console. No commercial disc launch, FPS,
other emulator, game binary, or firmware is part of this test.

Native video module IDs and guest AU/notification terminology are checked
against the open [PSL1GHT sysmodule header](https://github.com/ps3dev/PSL1GHT/blob/560cfc56/ppu/include/sysmodule/sysmodule.h)
and [video decoder example](https://github.com/ps3dev/PSL1GHT/blob/560cfc56/samples/video/vdectest/source/main.c).
The bounded host-side sequence, original module-load ELF and generated-media
regressions do not import source or media from the example.

The optional guest VDEC imports in `hle/media/GuestVdec.cpp` use the public
[PSL1GHT VDEC declarations](https://github.com/ps3dev/PSL1GHT/blob/560cfc56/ppu/include/codec/vdec.h)
and [open callback example](https://github.com/ps3dev/PSL1GHT/blob/560cfc56/samples/video/vdectest/source/main.c)
for field ordering, callback messages and return codes; numeric export names
were checked against the [ps3ida module catalog](https://github.com/kakaroto/ps3ida/blob/master/ps3.xml).
No SDK, external implementation, guest sample code or sample media is copied.
The original guest test emits its own PPC64 instructions, uses synthetic AUs
and checks callback-side output bytes against a separate FFmpeg invocation.

### Guest keyboard input
The US 101-key subset uses the public
[PSL1GHT keyboard declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/io/kb.h)
and [numeric exports](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libio/exports.h).
Error codes/connection handling were checked against
[RPCS3's public keyboard module](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/Modules/cellKb.cpp);
no third-party implementation or keymaps are included. A newly generated
PPC64 ELF exercises the actual imports. See [scope and controls](docs/keyboard-input.md).

### Explicit cache checkpoints (LV2 and sys_fs fsync)

The guest descriptor and syscall 820 come from [PSL1GHT's public filesystem declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/file.h).
The sys_fs export ID 0x967A162B and its one-fd signature are listed in the [public PS3 export catalog](https://www.psdevwiki.com/ps3/VSH_Exports#sys_fs). Both entry points use the same VFS operation. Opening an archive binds a weak checkpoint lease to its virtual files; closing the archive releases its lock and invalidates any surviving file table. No frontend or game loader owns the guest callback.
For a writable virtual cache file backed by `--cache`, an explicit fsync commits the whole mounted cache snapshot, not a guest-supplied host path.
NOVA flushes the staging file using [FlushFileBuffers](https://learn.microsoft.com/windows/win32/api/fileapi/nf-fileapi-flushfilebuffers) and uses [write-through replacement](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-movefileexw) on Windows. On POSIX, fsync is applied to the staging file and both directories affected by rename.
A later guest execution error does not roll back a successful explicit checkpoint; later unsynced edits are discarded. RAM-only cache and session game data report ENOTSUP, and the current implementation accepts writable regular file descriptors only. A host I/O failure is reported and the dirty state is retained for retry.
Open PPC64 and host regressions validate process restart, held descriptor offset, dirty retry and preservation after a simulated staging failure. They do not simulate sudden power loss.

### Positioned ordinary file reads

The public [PS3 filesystem export catalog](https://www.psdevwiki.com/ps3/VSH_Exports#sys_fs)
lists the five guest arguments and the NID of `cellFsReadWithOffset`. NOVA follows the familiar
[positioned-read convention](https://man7.org/linux/man-pages/man2/pread.2.html): return data
from the requested offset without repositioning the guest descriptor. The open regression
interleaves an index lookup, ordinary reads and a short final read, then checks a full-width
offset and failures. The host-stream test reads a generated resource and verifies that ordinary
reading resumes at its own cursor. This is ordinary VFS I/O, not an assertion about any particular title.

### Publishing a guest-owned cache index

`cellFsRename`, `cellFsTruncate` and `cellFsFtruncate` use the existing VFS
operations, shared with LV2 calls 812, 831 and 832. The
[public sys_fs export table](https://www.psdevwiki.com/ps3/Ps3.xml) gives their
NIDs; [PSL1GHT's filesystem declarations](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/file.h)
give the corresponding arguments, including the 64-bit file sizes. An original
plain PPC64 guest shrinks and extends a staging file, replaces a previously
published index, then writes through the still-open file descriptor. A second
guest checks both filenames and the exact bytes after a process restart with a
private, host-selected cache archive. No title files or host-supplied guest paths
are needed.

The packed `sysFSStat` field order is from [PSL1GHT's public sysfs ABI](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/lv2/sysfs.h).
The guest may pass an unaligned record or a record split across virtual
mappings; neither requires physically contiguous host RAM. An original open
PPC64 test compares all 52 bytes from path and fd queries against contiguous
output, then unmaps one page and checks for EFAULT with its prefix untouched.
