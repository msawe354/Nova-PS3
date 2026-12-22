# Raw SPU signal notification channels

A guest PPU store to either raw problem-state signal register makes its
SPU read channel available, including when the value is zero. Each
channel is a single pending 32-bit word with its own overwrite/OR mode.
Reading clears the data/count; only an empty-to-valid transition latches
the corresponding S1/S2 event, regardless of mask. Events are acknowledged
separately from signal data. An empty RDCH remains at its instruction.

The raw configuration syscalls accept the two mode bits; reading raw
configuration writes **four** bytes to the guest. The test uses real PPU
store instructions, the raw MMIO aperture, and both guest signal channels.
It checks isolation across SPUs, simultaneous signals, a stalled read,
both modes, separate event ACK, and zero payload. This does not implement
MFC peer-SPE signal-send commands.

Sources: IBM/Sony/Toshiba [Cell Broadband Engine Architecture v1.02](
https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf),
sections 8.7, 9.6 and 9.12.8–9, and the [PSL1GHT SPU interface](
https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/spu.h)
for raw register offsets, per-channel mode bits and syscall output width.
