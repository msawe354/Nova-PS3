# Ordinary LV2 SPU thread groups

A PPU program can create and initialize normal SPU threads directly,
without a cellSpurs workload/taskset or a host-side dispatch call.

| PPU syscall | Implemented operation |
| --- | --- |
| 170 / 172 | Allocate a normal group; initialize a specific slot from a guest segment table and four 64-bit arguments. |
| 173 | Start a complete group or restart a joined group with the initial LS and registers. |
| 178 | Block the calling PPU until all threads exit or an SPU exits its group. Return cause and status. |
| 165 / 171 | Obtain a thread's own exit status; destroy a group and retire its thread IDs. |

The thread image is a guest-provided, unencrypted **segment table**, not
a file. Corresponding COPY sources are read in guest address space,
FILL words are written in big-endian order, and INFO records do not load
LS. Initialization checks the entry, LS bounds, mappings and output before
publishing the new thread. A blocked PPU yields to both SPUs; it cannot
return from join just because an SPU is waiting on a channel. Completion
revalidates both output mappings before writing either, so a waiter can
retry if another PPU unmapped its buffers.

An individual SPU exit takes its result from the outbound mailbox and
completes one thread. A group exit interrupts the other slots, including a
slot blocked on a signal. Separate direct and SPURS groups use the same
interpreter, MFC and worker ID namespace; their peer windows cannot cross
groups. This is bounded cooperative scheduling, not parallel host SPU
threads; it does not implement special group types, image-file import,
group preemption, exception handlers or event-port attachment.

**Reproduce:** `ctest -R direct_spu --output-on-failure` in the build
directory. The fixture generator writes two original big-endian PPC64
ELFs; each contains two original SPU machine-code segments. Before
this change the normal guest stopped at PPU PC 0x12c (syscall 170).
The PPU now creates both threads, validates failed initialization,
starts and joins the group, checks both SPU statuses, restarts and
destroys it. One SPU waits for its peer's fenced MFC signal, while the
other consumes a FILL and two halves of a 64-bit argument. The
second fixture exercises group exit while the peer is still waiting.
Both run in the CLI with JIT enabled and disabled. No graphics or
application frame rates are inferred.

Public interfaces: PSL1GHT [LV2 SPU syscalls](
https://github.com/ps3dev/PSL1GHT/blob/8dbf1bf917e7/ppu/include/sys/spu.h),
[image and segment declarations](
https://github.com/ps3dev/PSL1GHT/blob/8dbf1bf917e7/ppu/include/lv2/spu.h),
[thread exit](
https://github.com/ps3dev/PSL1GHT/blob/8dbf1bf917e7/spu/libsputhread/spu_thread_exit.c)
and [group exit](
https://github.com/ps3dev/PSL1GHT/blob/8dbf1bf917e7/spu/libsputhread/spu_thread_group_exit.c).
Register layout follows the IBM [SPU ABI, argument passing](
https://ps3linux.net/ps3-filez/cellsdk-docs/3.1/standards/SPU_ABI-Specification_1.9.pdf#page=18).

## Embedded plain SPU ELF

The ordinary `sysPrxForUser` imports `sysSpuElfGetInformation` (0x1ed454ce)
and `sysSpuElfGetSegments` (0xdb6b3250) turn a guest's **plain
big-endian ELF32 ET_EXEC, EM_SPU** into the entry point, descriptor count
and caller-allocated table for this path. For PT_LOAD, the file-backed
span is a COPY using a *guest effective address*, not an emulator pointer;
the remaining memory span is a zero FILL. Empty spans and PT_NULL take
no slots. The supported subset rejects other program-header types, an
entry outside executable file bytes, invalid local-store ranges, short
tables and inaccessible outputs. It does not parse container files,
perform relocation, or implement image import by path.

The third generated PPC64 ELF imports both routines. Instead of giving the
PPU prefabricated segment tables, it embeds two ELF32 SPU executables
with their own program headers and asks the emulated library to generate
the tables. The PPU checks the BSS record, then starts and joins the
two threads twice. Before this path the same client stopped at the first
unresolved import. The standalone differential tests check mixed
COPY/FILL, guest-virtual source and destination aliases, output canaries,
a malformed late segment and retry-safe error handling.

Additional provenance: PSL1GHT [two published NIDs](
https://github.com/ps3dev/PSL1GHT/blob/8dbf1bf917e7/ppu/sprx/liblv2/exports.h),
[module name](https://github.com/ps3dev/PSL1GHT/blob/8dbf1bf917e7/ppu/sprx/liblv2/config.h),
and [System V ELF program headers](
https://refspecs.linuxfoundation.org/elf/elfspec.pdf#page=40).

### Cooperative group yield

An ordinary managed SPU's STOP 0x100 is the action emitted by the open
[PSL1GHT group-yield wrapper](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/spu/libsputhread/spu_thread_group_yield.c).
It relinquishes the group's remaining cooperative quantum and continues from
the next instruction on a later scheduler pass. It does not require a mailbox
result, reset LS/registers, complete the group, or wake a PPU joiner. Resumption
starts the group's scan at the next architectural slot so that a repeated
yield in the first slot cannot starve a peer. This does not implement physical
SPU timeslicing or preemption.

`direct_spu_yield_jit0/1` start the open two-worker ELF, exchange a
peer DMA signal across yields and check the joined statuses through two
starts. `direct_spu_yield_fairness` checks the donated scheduling pass and
the preserved results with three workers in two groups.


### Replacing ordinary thread startup arguments

[PSL1GHT syscall 166](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/ppu/include/sys/spu.h)
can replace a slot's four 64-bit startup arguments before its first start or
after join. The implementation validates the full 32-byte input before
copying all eight big-endian halves. Restart uses that saved snapshot; the
guest buffer need not remain live. The call does not update executing or
unjoined threads in this supported subset. Stale thread IDs do not refer
to a newly created slot.

The `direct_spu_replace-args_jit0/1` ELF sets and replaces all four
arguments across two launches. Its SPU stores registers r3..r6 in local
store and transfers all 64 bytes to the PPU by MFC PUT. PPU checks every
lane and exit result, including after a short rejected replacement and
after overwriting the caller's input. It leaves the peer slot unchanged.

### Suspending and resuming an ordinary group

The public [PPU-side group controls](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/ppu/include/sys/spu.h)
174 and 175 suspend/resume a running normal SPU group without reconstructing
its image or clearing its registers, LS, queued signals or join state. Another
group can still run; a pending PPU join does not spuriously complete. The last
suspended group consumes no interpreter ticks and resume explicitly makes it
runnable. Unsupported group types remain unsupported.

The open `direct_spu_suspend_jit0/1` guest spends 2,048 PPU loop iterations
with the group suspended, observes that the delayed producer has not written
its DMA marker, resumes the group, and then verifies both SPU exit results and
the marker. A second start repeats the test. A separate handoff test has
a second PPU resume a joined-on group after a different group finished.

### External group termination

PPU syscall 177 can end a running or suspended ordinary group.
Its join reports the documented `SPU_THREAD_GROUP_JOIN_TERMINATED`
(cause 4) with the caller's 32-bit status, not the SPU-originated group-exit
or all-threads-exited causes. A PPU already waiting is made runnable. No
individual exit status is fabricated for a worker interrupted before its
own thread-exit instruction. See [PSL1GHT's join causes and group control
API](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/ppu/include/sys/spu.h).

The open `direct_spu_terminate_jit0/1` program terminates the group once
while running and once while suspended, checks that its DMA producer has not
run to completion, and performs a normal third start and join. The handoff
test terminates a suspended group from a different PPU and verifies that the
joiner receives the entire status word without disturbing the neighboring group.
