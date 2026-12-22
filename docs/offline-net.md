# Offline sys_net startup subset

The public [PSL1GHT declarations](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/ppu/include/net/net.h),
[export table](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/ppu/sprx/libnet/exports.h)
and [client initialization wrapper](https://github.com/ps3dev/PSL1GHT/blob/57d5fc47aede/ppu/sprx/libnet/init.c)
specify the ordinary module-0 load, three-word parameter block, 128-KiB
workspace example, zero flags, and finalization before unloading.

The supported offline profile requires a word-aligned, readable/writable
caller-owned work area at least as large as that example. This is a NOVA
support boundary, **not** a measured minimum on hardware. Initialization
retains its guest address and length without clearing its contents. Logical
adjacent pages may have different physical backing. NET is reported loaded
by sysmodule; an active workspace prevents unloading NET or globally
finalizing modules. Finalization releases the emulator's bookkeeping, not
guest-owned memory. Repeated/bad operations fail rather than resetting a
live session. Exact console error-code parity is not established for those
lifecycle failures; unsupported profiles receive a negative result.

The two error-location imports use separate big-endian guest words for each
live PPU, inside this workspace. A newly allocated pair starts at zero;
an ended PPU's pair can be reused. Access is checked again before returning
a pointer. Calling these helpers with no workspace returns a null pointer.
No network backend, socket descriptors, DNS queries, host connections,
network-interface status or PSN session are created or advertised.

`offline_net_guest_jit0/1` run a generated guest via `nova --elf`, from
module load through failed/valid init, error-word use, busy unload, finalize,
unload and reinitialize. `offline_net_state` exercises a disconnected
physical pool, invalid spans, permissions, sentinels, PPU-specific error
words and preservation of the caller's mapping. These are lifecycle tests,
not evidence of online gameplay or game frames.
