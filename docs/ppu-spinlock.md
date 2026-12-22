# Guest user-space spinlocks

`sysPrxForUser` now handles the four spin operations declared by
[PSL1GHT](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/ppu/include/lv2/spinlock.h)
at the [published NIDs](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/ppu/sprx/liblv2/exports.h).
Initialize and unlock clear a single aligned guest `s32`. TryLock acquires
an available word or returns LV2 busy without sleeping. Lock acquires or
waits. The guest lock value is opaque except for zero (available); no
hardware test for the exact held representation is claimed.

NOVA's CPU/DMA execution is cooperative on one host execution thread.
Checking and claiming the word takes place without an intervening guest
instruction or device tick. A contending Lock parks that PPU; the
scheduler only claims the word for the selected waiter. Guest reads,
inline releases and the kernel calls all use the same backing bytes,
including VM aliases; writes invalidate PPU/SPU reservations. Runnable
SPUs can advance while the last PPU is waiting. These guarantees would
need a common host atomic/memory protocol if guest execution becomes
parallel. This is not host-thread synchronization or a fairness guarantee.

As with a guest word access, unmapped, protected, misaligned, null and
MMIO pointers are diagnosed; void functions do not invent a success/error
result. The open `nova --elf` CTests exercise a three-PPU critical
section, including forced yields and two blocked contenders, with the
interpreter and the optional JIT. The word-level test covers aliases,
rejected pointers, adjacent memory, reservation invalidation and an actual
raw-SPU MFC PUT releasing a parked PPU. These tests do not establish a game
boot stage.

The sparse-load variant runs the same competing guest threads with the word
at VA 0x11001d00 in a separate writable PT_LOAD. A register-only access is
not enough: both the native acquisition and subsequent raw guest reads of
the word are checked against PPU backing/permissions. A separate word test
checks the exact end of a read-only high range and its adjacent canary.
