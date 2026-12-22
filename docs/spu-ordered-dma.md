# Ordered MFC transfers after a stalled list

NOVA's synchronous MFC can defer direct transfers and ordered list
descriptors behind an earlier same-tag list stall. A fence waits for older
work of its tag; a barrier also orders later work. An ordinary transfer
from another tag is unaffected. Descriptor arguments are captured at
issue, and list elements are read as that list progresses. Issuing a
fence does not stall the guest's WrCmd unless the shared queue is full.

A completing list resumes queued descriptors of its tag in order. A newly
stalled list needs a distinct acknowledgment. Pending descriptors count
against the existing 16-entry queue, and pending tag results are not
published until the tag completes. The implementation still rejects
concurrent same-tag lists without ordering and does not implement a fully
asynchronous MFC or general parallel command execution.

PUTQLLUC also occupies a shared queue slot and waits for older DMA work of
its tag, despite having no fence suffix. The unconditional 128-byte store
retires through tag status, not RdAtomicStat. A GETLLAR in the immediate
atomic sequencer can complete while these queued stores are waiting, as
can a queued store of an unrelated ready tag. The test checks two captured
unlock descriptors, all 128 bytes and reservation invalidation only when
the writes actually execute.

The standalone BARRIER command (0xC0) differs from a tag-local B suffix.
It waits for older commands across **all** tags, holds every younger queued
descriptor and consumes a shared slot while pending. A second barrier can
split the held work again. The barrier still has its own tag for reporting
completion; immediate/ANY/ALL queries include younger held work. Immediate
atomic operations stay independent, provided a queue slot is available.
The `mfc_global_barrier` guest-instruction test fills all 16 slots, waits on
two old tags, and checks two barriers, an intervening list stall, Qv, an
immediate GETLLAR and a queued lock-line store. This does not model cache
operations or a fully asynchronous pipeline.

MFCSYNC and MFCEIEIO implicitly form **tag-local** barriers even without
a B suffix. Their own tag's older stalled list and younger plain PUT are
ordered; independent tags can still proceed. These operations do not read
EA/LSA. All completed stores are already visible in the synchronous RAM
model; this does not add a cache-coherence or memory-attribute simulator.

Tag request channel 23 and result channel 24 have independent counts.
The synchronous MFC accepts an IMMEDIATE request even if an old conditional
request is pending or its result was already produced. The guest can poll
the write channel until its count is one, then consume the new mask result.
An unread result is replaced without creating a second Tg edge; an update
after a result has been drained creates a fresh edge even when its value is
zero. The `mfc_tag_cancellation` SPU program exercises both sides of this
race, exits its actual polling loop and sends 42 to its outbound mailbox.

Source: [Cell Broadband Engine Architecture v1.02](
https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf),
sections 7.2–7.6 (DMA ordering/commands), 7.9.1–7.9.3 (tag synchronization / global barrier), 7.8.4 (queued lock-line store), 9.3.5–9.3.8 (tag requests, results, list status/ACK), 9.12.1 (Tg event),
and 9.12.3 (queue availability). The `mfc_lists` guest-channel tests
exercise fenced and barrier lists, later ordinary transfers, independent
tags, full-queue backpressure, repeated stalls and captured addresses.
