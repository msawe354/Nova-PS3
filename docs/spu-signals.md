# SPU signal notification channels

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
both modes, separate event ACK, and zero payload.

For the existing managed SPURS worker IDs, LV2 calls 184/187/188 write a
signal or set/get the OR modes. A managed configuration read writes **eight**
bytes (big-endian), with both words checked before the write. Sending to an
unrelated or missing ID cannot wake this worker. Ordinary task dispatch and
temporary borrowing of an idle workload keep the same externally addressed
SNR bank: pending data, OR modes and separately acknowledged signal events
are neither discarded nor rewound when the old task registers/LS return.
This does not add the general-purpose SPU thread creation syscalls.

The open managed test creates and joins an SPU task ELF: it reads a
pre-dispatch SNR1, observes and acknowledges its event, waits on empty SNR2,
then returns the PPU's combined value 42. It also covers invalid pointers,
configuration width, and signal ownership across an idle-workload switch.

Managed worker programs can issue MFC SNDSIG, SNDSIGF, and SNDSIGB to
the two SNRs of a worker in their own group. The register is selected
by its group-relative address and receives one big-endian LS word, using
the destination's overwrite/OR mode. F and B use the existing tagged
descriptor queue: an unrelated tag can complete while a same-tag signal
waits behind a stalled list; a younger plain signal cannot pass an older
barrier. Invalid targets fail rather than being treated as RAM. This
does not implement raw-to-raw signal DMA. Managed PUT can also target the
two four-byte SNRs (see [peer local-store DMA](spu-peer-dma.md)).

The peer test runs original instruction fragments on two distinct SPUs,
with a decoy group using the same indices. It checks byte order, waiting
receivers, independent tags, ACK ordering, both SNRs and malformed transfers.
Address constants come from
[PSL1GHT's SPU-side header](https://github.com/ps3dev/PSL1GHT/blob/master/spu/include/sys/spu_thread.h);
see CBEA §§7.9.4–7.9.5 for the transfer and ordering rules.

Sources: IBM/Sony/Toshiba [Cell Broadband Engine Architecture v1.02](
https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf),
sections 8.7, 9.6 and 9.12.8–9, and the [PSL1GHT SPU interface](
https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/spu.h)
for raw register offsets, per-channel mode bits and syscall output width.
