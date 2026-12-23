"""Exercise the sys_fs guest ABI on two adjoining, physically reversed VM mappings.

Only the supplied emulator, an original plain PPC64 ELF, and an empty virtual
cache directory are used. This deliberately avoids the host unit test's fixtures.
"""
import sys
from PlainPpuProbe import Guest, run_guest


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


if __name__ == "__main__":
    run_guest(sys.argv[1], make_guest(), "nova-readdir-")
