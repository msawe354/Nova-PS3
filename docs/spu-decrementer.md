# SPU decrementer delivery

The guest writes a 32-bit countdown to WrDec. While it runs, a transition
from nonnegative to negative latches Tm independently of the event mask.
This includes a transition caused by a write, one tick after writing zero,
and another full 32-bit period after an earlier underflow. Sampling uses
64-bit elapsed time so a cooperative worker need not execute on every tick.

Acknowledging Tm while it is masked stops the counter even if no event was
pending. Acknowledging while enabled clears the latch and leaves it running.
A later WrDec starts it again. Event reads do not acknowledge Tm. While
timer interrupts are enabled, ordinary SPU instruction boundaries check
for a pending tick before fetching the next guest instruction. This is
not an asynchronously executing host SPU thread or privileged MFC_CNTL
halt/resume emulation.

Source: IBM/Sony/Toshiba [Cell Broadband Engine Architecture v1.02](
https://www.cresco.enea.it/LA1/cresco_sp14_ylichron/CBE-docs/CBEA_v1.02_11Oct2007_pub.pdf),
sections 9.7, 9.11 (event channels), and 9.12.5. The open
`spu_decrementer` test supplies deterministic ticks, executes its own
SPU interrupt handler and resumes the interrupted instruction; no wall
clock sleep, firmware, or game is required.
