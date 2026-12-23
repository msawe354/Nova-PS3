"""Exercise the sys_fs guest ABI on two adjoining, physically reversed VM mappings.

Only the supplied emulator, an original plain PPC64 ELF, and an empty virtual
cache directory are used. This deliberately avoids the host unit test's fixtures.
"""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


class Guest:
    def __init__(self):
        self.image = bytearray(4096)
        self.pc = 0x100
        # A single RWX load segment and a process import descriptor, big-endian ELF64.
        fields = {0: 0x7f454c46, 4: 0x02020100, 16: 0x00020015, 20: 1,
                  28: self.pc, 36: 64, 52: 0x00400038, 56: 0x00020000,
                  64: 1, 68: 7, 100: len(self.image), 108: len(self.image),
                  120: 0x60000002, 140: 0x900, 164: 32, 0x900: 32,
                  0x904: 0x1b434cec, 0x918: 0x940, 0x91c: 0x940 + 3 * 44}
        for addr, word in fields.items():
            self.word(addr, word)

    def word(self, addr, value):
        struct.pack_into(">I", self.image, addr, value & 0xffffffff)

    def text(self, addr, value):
        raw = value.encode("ascii")
        self.image[addr:addr + len(raw)] = raw

    def imports(self, index, module, nids):
        rec, names = 0x940 + 44 * index, 0xa80 + 24 * index
        ids, ptrs = 0xae0 + 32 * index, 0xb50 + 32 * index
        for field, value in [(0, 0x2c000001), (4, len(nids)), (16, names), (20, ids), (24, ptrs)]:
            self.word(rec + field, value)
        self.text(names, module)
        stubs = []
        for j, nid in enumerate(nids):
            stub = 0xc00 + index * 32 + j * 4
            self.word(ids + j * 4, nid)
            self.word(ptrs + j * 4, stub)
            self.word(stub, 0x4e800020)
            stubs.append(stub)
        return stubs

    def insn(self, code):
        if self.pc >= 0x900:
            raise ValueError("guest code overlaps its process descriptor")
        self.word(self.pc, code)
        self.pc += 4

    def dform(self, opcode, rt, ra, imm):
        self.insn((opcode << 26) | (rt << 21) | (ra << 16) | (imm & 0xffff))

    def li(self, r, v): self.dform(14, r, 0, v)
    def lis(self, r, v): self.dform(15, r, 0, v)
    def lw(self, r, addr, base=0): self.dform(32, r, base, addr)
    def sw(self, r, addr, base=0): self.dform(36, r, base, addr)

    def call(self, stub):
        self.insn(0x48000001 | ((stub - self.pc) & 0x03fffffc))

    def syscall(self, number):
        self.li(11, number)
        self.insn(0x44000002)

    def expect(self, reg, value, failure):
        self.insn(0x2c000000 | (reg << 16) | (value & 0xffff))  # cmpwi
        self.insn(0x41820010)  # beq over the three-instruction failure exit
        self.li(3, failure)
        self.syscall(3)

    def expect_word(self, reg, value, failure):
        self.dform(27, reg, reg, value >> 16)  # xoris
        self.expect(reg, value & 0xffff, failure)


def make_guest():
    g = Guest()
    mount, = g.imports(0, "cellSysutil", [0x1e7bff94])
    opendir, readdir, closedir = g.imports(1, "sys_fs", [0x3f61245c, 0x5c74903d, 0xff42dcc3])
    allocate, map_memory = g.imports(2, "sysPrxForUser", [0xb257540b, 0xdc578057])

    param, fd, base, lower, upper, count, entry = 0xd00, 0xdc0, 0xdc4, 0xdc8, 0xdcc, 0xdd0, 0xe00
    g.text(param, "NOVA-DIR")
    g.li(3, param); g.call(mount); g.expect(3, 0, 1)
    g.li(3, param + 32); g.li(4, fd); g.call(opendir); g.expect(3, 0, 2)

    # Reserve a 256 MiB virtual range but back only its first two 1 MiB pages.
    g.lis(3, 0x1000); g.li(4, 0x400); g.li(5, 0); g.li(6, base)
    g.syscall(330); g.expect(3, 0, 3)
    for slot in (upper, lower):
        g.lis(3, 0x10); g.li(4, 0x400); g.li(5, slot); g.call(allocate); g.expect(3, 0, 4)
    for slot, pages in [(lower, 0), (upper, 0x10)]:
        g.lw(3, base); g.dform(15, 3, 3, pages); g.lw(4, slot); g.lis(5, 4)
        g.call(map_memory); g.expect(3, 0, 5)
    g.lw(31, base); g.dform(15, 31, 31, 0x10)  # r31 = first byte of the second mapping

    # "." crosses the split with the first four bytes on the lower virtual page.
    g.li(6, -1); g.sw(6, 0, 31)
    g.lw(3, fd); g.dform(14, 4, 31, -4); g.li(5, count); g.call(readdir); g.expect(3, 0, 38)
    g.lw(6, -4, 31); g.expect_word(6, 0x01012e00, 6)
    g.lw(6, 0, 31); g.expect(6, 0, 7)
    g.lw(6, count + 4); g.expect(6, 258, 8)

    # Next the count crosses the split; "..", count=258, then EOF, with the record untouched.
    g.lw(3, fd); g.li(4, entry); g.dform(14, 5, 31, -4); g.call(readdir); g.expect(3, 0, 39)
    g.lw(6, -4, 31); g.expect(6, 0, 9)
    g.lw(6, 0, 31); g.expect(6, 258, 10)
    g.lw(6, entry); g.expect_word(6, 0x01022e2e, 11)

    g.li(6, 57); g.sw(6, entry)
    g.lw(3, fd); g.li(4, entry); g.dform(14, 5, 31, -4); g.call(readdir); g.expect(3, 0, 40)
    g.lw(6, 0, 31); g.expect(6, 0, 12)
    g.lw(6, entry); g.expect(6, 57, 13)
    g.lw(3, fd); g.call(closedir); g.expect(3, 0, 14)
    g.li(3, 42); g.syscall(3)
    return g.image


def main(runner):
    with tempfile.TemporaryDirectory(prefix="nova-readdir-") as scratch:
        image = Path(scratch) / "probe.elf"
        image.write_bytes(make_guest())
        for jit in ("0", "1"):
            proc = subprocess.run([runner, "--elf", str(image)], env=dict(os.environ, NOVA_JIT=jit),
                                  capture_output=True, text=True, timeout=20)
            if proc.returncode != 0 or "PPU exit: 42" not in proc.stdout.splitlines():
                raise RuntimeError(f"JIT={jit}, process={proc.returncode}: {proc.stdout}{proc.stderr}")


if __name__ == "__main__":
    main(sys.argv[1])
