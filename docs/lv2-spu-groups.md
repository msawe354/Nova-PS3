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
