# SPU lock-line reservation-lost event

An SPU that acquires a 128-byte line via GETLLAR can wait on the Lr event
rather than continuously reading the line. Tracked writes by a PPU or a
peer SPU invalidate the physical reservation, even when the stored value
is unchanged. NOVA latches Lr on the next guest channel observation or
interrupt check. A replacement GETLLAR for a different physical line
does not itself write the prior line or create an external-snoop event.
Reacquiring cannot discard an event from an earlier external write.

The event mask controls delivery, not whether the loss is remembered.
RdEventStat does not consume Lr. WrEventAck clears it, and an invalidated
ticket cannot reassert a duplicate. Completing the guest's own successful
PUTLLC consumes its ticket without manufacturing an external loss.

Source: IBM/Sony/Toshiba [Cell Broadband Engine Architecture v1.02](
https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf),
sections 7.8.1, 9.11.1 and 9.12.10. For the distinction between a local
atomic-unit action and a snooped modification, see IBM's [Cell Broadband
Engine Programming Handbook v1.1](https://informatica.uv.es/docencia/iiguia/asignatu/2000/AAC/ps3/documentacion/CBE_Handbook_v1.1_24APR2007_pub.pdf),
section 18.6.4. The `spu_reservation_event` integration test
uses original guest instructions, tracked RAM, and a peer DMA; it checks
blocked reads, masked delivery, duplicate suppression, interrupt entry
and the saved PC. This is not privileged atomic-flush emulation or a
claim that guest processors execute concurrently on host threads.
