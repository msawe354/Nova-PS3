# Process-private LV2 semaphores

The open [PSL1GHT semaphore ABI](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/sem.h)
defines syscalls 90–94 and 114, the guest attribute layout, and microsecond wait
timeouts (zero means no deadline). This implementation is process-private:
FIFO and priority protocols are supported. Shared IPC is explicitly unsupported.
A single guest is bounded to 8192 live semaphore objects.

Waiters are parked in the existing cooperative PPU scheduler. An available permit
is consumed atomically; a post hands permits directly to already waiting threads
before increasing the public count. An overflow rejects the entire post. FIFO
uses arrival order, priority uses the live guest priority and FIFO for ties.
Deadline and signaled states are distinct: a late post cannot erase a timeout.
Destroy refuses objects with pending waiters. No host thread, OS semaphore or
host busy loop is created. This does not implement unrelated LV2 synchronization.

The [upstream LV2 model](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/Cell/lv2/sys_semaphore.cpp)
was consulted for return conditions (busy, invalid count, unknown ID), not used
as source code. The architecture and tests are original. The generated, plain
big-endian PPC64 ELF calls the public syscalls, checks non-blocking and timed
wait results, then creates a second guest PPU to post and joins it. It runs with
both the interpreter and JIT. Host-side tests control wait order and test error
paths. No game input, firmware, commercial container or keys are needed.
