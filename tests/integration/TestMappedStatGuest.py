"""The packed 52-byte status record can straddle unrelated guest RAM mappings."""
import sys
from PlainPpuProbe import Guest, reversed_pair, run_guest


def make_guest(first_is_fd):
    g = Guest()
    mount, = g.imports(0, "cellSysutil", [0x1e7bff94])
    opened, write, stat, fstat = g.imports(1, "sys_fs", [0x718bf5f8, 0xecdcf2ab, 0x7de6dced, 0xef3efa34])
    alloc, map_memory, unmap = g.imports(2, "sysPrxForUser", [0xb257540b, 0xdc578057, 0x4643ba6e])
    cache, path, fd, base, lower, upper, count, control = 0xc60, 0xcf0, 0xd20, 0xd24, 0xd28, 0xd2c, 0xd30, 0xd40
    g.text(cache, "NOVA-PACKED"); g.text(path, "/dev_hdd1/cache/index")
    g.li(3, cache); g.call(mount); g.expect(3, 0, 1)
    g.li(3, path); g.li(4, 0x202); g.li(5, fd); g.call(opened); g.expect(3, 0, 2)
    g.lw(3, fd); g.li(4, cache); g.li(5, 11); g.li(6, count); g.call(write); g.expect(3, 0, 3)
    reversed_pair(g, alloc, map_memory, base, lower, upper)

    def query(is_fd, output, register=0):
        if is_fd: g.lw(3, fd)
        else: g.li(3, path)
        g.dform(14, 4, register, output); g.call(fstat if is_fd else stat)

    # Preserve a conventional control record. The guest compares all 52 bytes,
    # including the timestamps, without consulting the emulator host.
    query(not first_is_fd, control); g.expect(3, 0, 6)
    g.lw(9, control + 36); g.expect(9, 0, 7); g.lw(9, control + 40); g.expect(9, 11, 7)
    g.lw(9, control + 44); g.expect(9, 0, 7); g.lw(9, control + 48); g.expect(9, 4096, 7)
    for which, split in [(first_is_fd, 7), (not first_is_fd, 39)]:
        # One split falls inside a u32, the other inside the u64 file-size field.
        g.li(8, 97); g.dform(38, 8, 31, -split - 1); g.dform(38, 8, 31, 52 - split)
        query(which, -split, 31); g.expect(3, 0, 39 if which else 38)
        g.dform(14, 4, 31, -split); g.li(5, control); g.li(8, 52)
        loop = g.pc
        g.dform(34, 9, 4, 0); g.dform(34, 10, 5, 0)  # lbz
        g.insn(0x7c000000 | (9 << 16) | (10 << 11)); g.insn(0x41820010)  # cmpw; beq
        g.li(3, 12); g.syscall(3)
        g.dform(14, 4, 4, 1); g.dform(14, 5, 5, 1); g.dform(14, 8, 8, -1)
        g.insn(0x2c080000); g.insn(0x40820000 | ((loop - g.pc) & 0xfffc))  # cmpwi; bne
        for at in (-split - 1, 52 - split):
            g.dform(34, 9, 31, at); g.expect(9, 97, 13)

    # The second page is now genuinely absent: fail without writing any prefix.
    g.dform(14, 3, 31, 0); g.li(4, count); g.call(unmap); g.expect(3, 0, 14)
    g.li(9, 99)
    for at in range(-7, 0):
        g.dform(38, 9, 31, at)
    for which in (False, True):
        query(which, -7, 31); g.expect_word(3, 0x8001000d, 15)
        for at in range(-7, 0):
            g.dform(34, 9, 31, at); g.expect(9, 99, 16)
    g.li(3, 42); g.syscall(3)
    return g.image


if __name__ == "__main__":
    for fd_first in (False, True):
        run_guest(sys.argv[1], make_guest(fd_first), "nova-packed-stat-")
