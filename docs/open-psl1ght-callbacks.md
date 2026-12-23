# Unfinalized plain PSL1GHT callback descriptors

A PSL1GHT system utility wrapper passes the address of the final eight bytes
of a 24-byte native PPC64 function descriptor to the 32-bit callback ABI.
The public toolchain's linker normally packs the entry address and TOC there.
A plain pre-finalization ELF may have zero in that field while still carrying
the two native addresses in its allocated `.opd` section. See PSL1GHT's
[wrapper](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/ppu/sprx/libsysutil/sysutil_wrapper.c#L72-L75),
[pointer conversion](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/ppu/include/ppu-asm.h#L7-L14)
and [linker](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/tools/sprxlinker/linker.c#L147-L157).

For that already-recognized plain ELF profile only, the loader indexes exact
compact-word addresses. It requires a unique, allocated, writable PROGBITS
section whose file/VA extents match a readable and writable PT_LOAD; records
have 24-byte stride and 8-byte alignment. Each saved entry originated in
actual file-backed executable text, with a 32-bit native code address and
TOC and an empty compact field. Section flags never grant execute permission.

Sysutil checks the compact descriptor first. On an empty compact field,
only the indexed address qualifies, and all native and compact words must
still match the original record and the target must remain executable.
No file or guest bytes are patched; this is not an ELF relinker and does not
rewrite descriptors accessed directly from guest code. There is no backscan
from an arbitrary pointer. Already finalized and ordinary caller-created
compact descriptors retain their existing behavior.

The authored PPC64 guest runs a callback registration through the import,
checks its result, and polls. The integration test enqueues an event and
checks its arguments and TOC written back by the guest callback; tests also
reject lookalikes, malformed metadata, changed records and unmapped memory.

The independent runner also exercises the full path without a host-injected
event: an authored guest checks that its output starts at zero, registers the
descriptor, opens a headless dialog, and calls CheckCallback. The guest accepts
only DRAW_BEGIN with the original user data and descriptor TOC, and verifies
the original compact words were not changed. It distinguishes rejection at
registration from a later failure to run the callback. Packed and native
descriptors are checked at low and sparse executable addresses, with separate
malformed-record controls. This is an open ELF integration test, not a claim
about any commercial game's initializer.

The [PSL1GHT thread wrapper](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/ppu/sprx/liblv2/thread_wrapper.c#L5-L10)
passes the same compact pointer to the thread-creation import. Thread creation
now shares the validated descriptor resolver with sysutil. The caller gets a
guest error for invalid entries before any child ID, stack, or TLS is allocated.
The independent worker test actually creates and joins the thread: the child
uses its entry TOC to initialize zero-filled guest output with its argument,
then exits. Rejected descriptors leave both halves of the output ID unchanged.

### Worker allocation from a callback

The open-only `open_elf_worker_memory_output` regression connects both guest
procedures. The main PPU checks a zero-initialized pointer, opens a headless
dialog and polls it. The DRAW_BEGIN callback creates and joins a child with
a different TOC. Only the child asks LV2 for a 64 KiB allocation, writes its
callback argument to the new object and exits. The caller then reads the
field through the returned pointer, frees the object, and checks its free
memory has been restored. With no poll the pointer stays zero.

[PSL1GHT's public sysMemoryAllocate wrapper](https://github.com/ps3dev/PSL1GHT/blob/081ae4b964fc/ppu/include/sys/memory.h#L27-L37)
passes the caller's output pointer to syscall 348. The guest can place this
word, or the memory-information result of 352, in a writable high PT_LOAD.
Previously those calls checked physical pages directly: a low output worked
but a high allocation output got EFAULT and stayed zero; the high information
output caused a host error instead of returning to the worker. They now check
guest-effective write access before touching the output or allocating RAM.
The unchanged low control plus independent high allocation, high information
and both-high variants all verify the same field. Other controls verify
EFAULT without a leak for read-only output, and that an incomplete information
result does not overwrite its first word.

To keep one generated two-high-output example (no external asset needed):
`node open-elf/TestWorkerMemoryOutput.cjs --emit-demo NEW.elf`. Run it with
`nova-open --elf NEW.elf` and expect guest exit 42. These are functional
observations on this guest and do not identify an initializer in any other program.
