"""An original guest reads a resource index while a sequential reader is active."""
import sys
from PlainPpuProbe import Guest, run_guest


def make_guest():
    g = Guest(module_count=2)
    mount, = g.imports(0, "cellSysutil", [0x1e7bff94])
    opened, read, write, close, pread, seek = g.imports(
        1, "sys_fs", [0x718bf5f8, 0x4d5ff8e2, 0xecdcf2ab, 0x2cb51f0d, 0x0d5b4a14, 0xa397d042])
    param, path, fd, count, raw, out, big = 0xc60, 0xcd0, 0xd00, 0xd08, 0xd20, 0xd40, 0xd60
    g.text(param, "NOVA-INDEX")
    g.text(path, "/dev_hdd1/cache/assets")
    g.text(raw, "NOVAxyz!IDX!data")
    g.word(big, 1)  # 64-bit offset 0x100000000, not offset zero
    g.li(3, param); g.call(mount); g.expect(3, 0, 10)
    g.li(3, path); g.li(4, 0x202); g.li(5, fd); g.call(opened); g.expect(3, 0, 11)
    g.lw(3, fd); g.li(4, raw); g.li(5, 16); g.li(6, count); g.call(write); g.expect(3, 0, 12)
    g.lw(3, fd); g.li(4, 0); g.li(5, 0); g.li(6, count); g.call(seek); g.expect(3, 0, 13)

    def seq(word, stage):
        g.lw(3, fd); g.li(4, out); g.li(5, 4); g.li(6, count); g.call(read); g.expect(3, 0, stage)
        g.lw(9, out); g.expect_word(9, word, stage)
        g.lw(9, count + 4); g.expect(9, 4, stage)

    def position(offset, size, dest=out, nread=count, high=False):
        g.lw(3, fd)
        if high:
            g.insn((58 << 26) | (4 << 21) | big)  # ld r4,big(0)
        else:
            g.li(4, offset)
        g.li(5, dest); g.li(6, size); g.li(7, nread); g.call(pread)

    seq(0x4e4f5641, 14)  # "NOVA", fd cursor now 4
    position(8, 4); g.expect(3, 0, 15)
    g.lw(9, out); g.expect_word(9, 0x49445821, 15)  # "IDX!"
    g.lw(9, count); g.expect(9, 0, 15); g.lw(9, count + 4); g.expect(9, 4, 15)
    seq(0x78797a21, 16)  # "xyz!", not "data" after looking up the index

    g.lis(9, 0x5555); g.dform(24, 9, 9, 0x5555); g.sw(9, out)
    position(14, 8); g.expect(3, 0, 17)
    g.lw(9, out); g.expect_word(9, 0x74615555, 17)  # tail "ta", canary retained
    g.lw(9, count + 4); g.expect(9, 2, 17)
    position(0, 4, high=True); g.expect(3, 0, 18)
    g.lw(9, count + 4); g.expect(9, 0, 18); g.lw(9, out); g.expect_word(9, 0x74615555, 18)

    g.li(9, 61); g.sw(9, count + 4)
    position(0, 4, dest=0); g.expect_word(3, 0x8001000d, 19)
    g.lw(9, count + 4); g.expect(9, 61, 19)
    position(0, 4, nread=-1); g.expect_word(3, 0x8001000d, 20)
    g.lw(9, out); g.expect_word(9, 0x74615555, 20)
    seq(0x49445821, 21)  # cursor was still 8 after short read, EOF and faults

    g.lw(3, fd); g.call(close); g.expect(3, 0, 22)
    position(0, 4); g.expect_word(3, 0x8001002a, 23)  # EBADF
    g.li(3, 42); g.syscall(3)
    return g.image


if __name__ == "__main__":
    run_guest(sys.argv[1], make_guest(), "nova-asset-index-")
