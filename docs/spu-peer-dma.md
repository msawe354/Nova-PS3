# Managed SPU local-store DMA

A managed SPU can address local store on a worker in its own group using
the group-relative aperture starting at 0xF0000000, with 1 MiB between
worker indices. Only the first 256 KiB is local store. MFC GET/PUT,
including their fenced, barrier and list paths, transfer bytes directly
between the two local stores rather than looking up a PPU VM mapping.
Short transfers preserve their lane within a 16-byte aligned group; the
source and complete destination span must be valid before any byte moves.
Four-byte PUTs to either peer SNR are also supported. This is not generic
access to every problem-state register, and does not add raw SPU DMA.

The integration test executes two short guest programs: worker 0 sends
16 KiB and rings SNR1; worker 1 GETs a separate slice, echoes the whole
block, and replies via SNR2. A scatter/gather pair tests mixed-size
peer PUTL/GETL elements. The test compares every byte, checks unaffected
PPU RAM and another group's same-index worker, sweeps the natural short
lanes through the last LS byte, and rejects mixed LS/register ranges.

Map: [PSL1GHT PPU documentation](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/sys/spu.h)
and [SPU address constants](https://github.com/ps3dev/PSL1GHT/blob/master/spu/include/sys/spu_thread.h).
Transfer alignment: IBM/Sony/Toshiba [CBEA v1.02](
https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf),
§7.2 and §8.1.
