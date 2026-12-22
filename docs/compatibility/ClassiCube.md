# ClassiCube (PS3): Boot, not Intro

Source: the plain ELF from the official [PS3 job](https://github.com/ClassiCube/ClassiCube/actions/runs/51013144491)
for b234c4f. The [same revision's packaging metadata](https://github.com/ClassiCube/ClassiCube/blob/b234c4f/misc/ps3/sfo.xml)
specifies CUBE00200 and APP_VER 01.40. No packaged executable is needed.

On 2026-12-22, Linux x86-64 Release build c44aef9, AMD EPYC 9V45:
`nova --elf ClassiCube-PS3.elf` and `NOVA_JIT=0 nova --elf ClassiCube-PS3.elf`
reached the guest entry and initialization code, then stopped on the same
unresolved sysPrxForUser import, PC 0x10f750, NID 0x8c2bb498. The
[loader report](../OPEN_PSL1GHT_BOOT.md) describes static versus executed
imports. The GPU was not reached. Audio, controls and gameplay were not
observed, and no guest frame rate was measured. Mesa lavapipe 25.0.7 was
available only for independent renderer regression testing.
