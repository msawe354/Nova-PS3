# ClassiCube (PS3): Boot, not Intro

Source: the plain ELF from the official [PS3 job](https://github.com/ClassiCube/ClassiCube/actions/runs/51013144491)
for b234c4f. The [same revision's packaging metadata](https://github.com/ClassiCube/ClassiCube/blob/b234c4f/misc/ps3/sfo.xml)
specifies CUBE00200 and APP_VER 01.40. No packaged executable is needed.

## Tested revision 58833d7 (2026-12-22)

On Debian 13 x86-64 (AMD EPYC 9V45), the unchanged ELF passed the earlier
spinlock initialization in both PPU modes. With `NOVA_FRAME_STATS=1` and
`NOVA_JIT=0` or `1`, `nova --elf ClassiCube-PS3.elf` entered the guest
at 0x103f8 and returned the same error in both runs:

- PC 0xf8800 in .__getreent, LR 0x10b050, instruction 0xebe90000 (ld).
- The guest computed r9 from r13 minus 0x7000. Its reported r9 and fault
  address were both 0xffffffffffff9000, which identifies r13 as zero here.
- No game frame, menu, audio or gameplay was observed. Game FPS is unknown.

The separate static import check resolved 98 of 398 imports across six
libraries, with 300 unresolved and no invalid addresses. These counts do not
tell us which imports the game will call next.

## Earlier evidence: c44aef9

On 2026-12-22, Linux x86-64 Release build c44aef9, AMD EPYC 9V45:
`nova --elf ClassiCube-PS3.elf` and `NOVA_JIT=0 nova --elf ClassiCube-PS3.elf`
reached the guest entry and initialization code, then stopped on the same
unresolved sysPrxForUser import, PC 0x10f750, NID 0x8c2bb498. The
[loader report](../OPEN_PSL1GHT_BOOT.md) describes static versus executed
imports. The GPU was not reached. Audio, controls and gameplay were not
observed, and no guest frame rate was measured. Mesa lavapipe 25.0.7 was
available only for independent renderer regression testing.
