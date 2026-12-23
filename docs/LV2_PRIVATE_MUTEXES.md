# Process-private LV2 mutexes

The open [PSL1GHT mutex ABI](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/mutex.h)
defines syscalls 100 through 104, a 40-byte guest attribute and microsecond lock
timeouts. These are kernel handle mutexes, not the existing userspace lightweight
mutex layout. The implementation owns memory separately from the guest's output
word. Creation is bounded to 8192 live objects. A recursively acquired mutex
remains owned until its last unlock; other threads cannot release it. An unlock
assigns the next eligible owner before making that thread runnable. Finite
deadlines interrupt contention, not ownership. Priority selection uses current
guest priority, with arrival order for ties. These are cooperative PPU waits,
not host locks or host polling. Shared, adaptive and priority-inheritance modes
are explicitly unsupported. This does not implement kernel condition variables.

[Open reference](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/lv2/sys_mutex.h)
for recursion and return conditions; implementation and tests are original.
The independently compiled PPC64 ELF uses the real guest thread creation
import, two PPU threads, a private semaphore and a join. It checks actual
ownership transfer, non-owner unlock, a finite timeout and recursive retention.
The scheduler test directly controls the order of three guest PPUs. No SDK
binaries, firmware, private keys or protected inputs are required.
