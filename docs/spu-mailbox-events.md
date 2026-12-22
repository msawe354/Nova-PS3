# Raw SPU outbound mailbox availability

When a PPU consumes a word from a full one-word outbound mailbox, the SPU
may post the next word without stalling. The normal mailbox latches the Le
event (0x80) on this transition; the interrupt mailbox latches Me (0x40).
These are pending events independent of the current SPU mask. A successful
read can wake a guest waiting in `RdEventStat`, but just testing a mailbox,
trying to drain an empty one, or providing an invalid LV2 result buffer
must not generate a new edge. Explicit SPU event ACK clears each bit.
A pending word can be zero.

The open test executes SPU channel instructions and a PPU `lwz` through
the raw MMIO decoder, consumes interrupt mail through LV2 syscall 163, and
checks simultaneous edges, independent masks and ACK, counts, empty reads,
and a second full-to-empty cycle. It does not emulate PPU interrupt delivery.

Reference: IBM/Sony/Toshiba, [Cell Broadband Engine Architecture v1.02](
https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf),
§§9.12.6–9.12.7.
