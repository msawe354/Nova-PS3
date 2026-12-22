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
asynchronous MFC, global barriers, or more general command scheduling.

PUTQLLUC also occupies a shared queue slot and waits for older DMA work of
its tag, despite having no fence suffix. The unconditional 128-byte store
retires through tag status, not RdAtomicStat. A GETLLAR in the immediate
atomic sequencer can complete while these queued stores are waiting, as
can a queued store of an unrelated ready tag. The test checks two captured
unlock descriptors, all 128 bytes and reservation invalidation only when
the writes actually execute.

Source: [Cell Broadband Engine Architecture v1.02](
https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf),
sections 7.2–7.6 (DMA ordering/commands), 7.8.4 (queued lock-line store), 9.3.7–9.3.8 (list status/ACK),
and 9.12.3 (queue availability). The `mfc_lists` guest-channel tests
exercise fenced and barrier lists, later ordinary transfers, independent
tags, full-queue backpressure, repeated stalls and captured addresses.
