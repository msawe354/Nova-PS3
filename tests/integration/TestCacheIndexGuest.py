"""Publish and reopen an original cache index using public filesystem imports."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from PlainPpuProbe import Guest, run_guest

RENAME, TRUNC, FTRUNC = 0xf12eecc8, 0xc9dc3ac5, 0x0e2939e5
ENOENT, EBADF, ENOSPC = 0x80010006, 0x8001002a, 0x80010023


def make_guest(resume=False):
    g = Guest(2)
    mount, = g.imports(0, "cellSysutil", [0x1e7bff94])
    opened, write, read, close, rename, trunc, ftrunc, fstat = g.imports(1, "sys_fs", [
        0x718bf5f8, 0xecdcf2ab, 0x4d5ff8e2, 0x2cb51f0d, RENAME, TRUNC, FTRUNC, 0xef3efa34])
    param, stage, live, bad, raw, fd, count, out, meta, huge = (
        0xc60, 0xcf0, 0xd20, 0xd50, 0xda0, 0xdb0, 0xdb8, 0xdc0, 0xde0, 0xe20)
    g.text(param, "NOVA-CACHE-INDEX")
    g.text(stage, "/dev_hdd1/cache/index.tmp")
    g.text(live, "/dev_hdd1/cache/index.bin")
    g.text(bad, "/dev_hdd1/cache/absent/index.bin")
    g.text(raw, "HEADtailDONE")
    g.word(huge, 1)  # 2^32: must not truncate the size argument to zero.
    g.li(3, param); g.call(mount); g.expect(3, int(resume), 10)

    def open_file(name, flags):
        g.li(3, name); g.li(4, flags); g.li(5, fd); g.call(opened)

    def transfer(stub, data, n, step):
        g.lw(3, fd); g.li(4, data); g.li(5, n); g.li(6, count); g.call(stub); g.expect(3, 0, step)
        g.lw(9, count); g.expect(9, 0, step)
        g.lw(9, count + 4); g.expect(9, n, step)

    def check_size(size, step):
        g.lw(3, fd); g.li(4, meta); g.call(fstat); g.expect(3, 0, step)
        g.lw(9, meta + 36); g.expect(9, 0, step)
        g.lw(9, meta + 40); g.expect(9, size, step)

    def move(src, dst):
        g.li(3, src); g.li(4, dst); g.call(rename)

    def shut(step):
        g.lw(3, fd); g.call(close); g.expect(3, 0, step)

    if not resume:
        # Start with an existing index, then build the next one under a temporary name.
        open_file(live, 0x202); g.expect(3, 0, 11)
        transfer(write, raw + 4, 4, 12); shut(13)
        open_file(stage, 0x202); g.expect(3, 0, 14)
        transfer(write, raw, 8, 15)
        g.lw(3, fd); g.li(4, 4); g.call(ftrunc); g.expect(3, 0, 16); check_size(4, 17)
        g.li(3, stage); g.li(4, 12); g.call(trunc); g.expect(3, 0, 18); check_size(12, 19)
        # Truncation kept the fd at 8: read zero-filled [8,12), not the header at 0.
        transfer(read, out, 4, 20); g.lw(9, out); g.expect(9, 0, 20)
        g.lw(3, fd); g.insn((58 << 26) | (4 << 21) | huge); g.call(ftrunc)
        g.expect_word(3, ENOSPC, 21); check_size(12, 21)
        move(stage, bad); g.expect_word(3, ENOENT, 22)
        move(stage, live); g.expect(3, 0, 23)
        # The open source descriptor must still reference the promoted file, at offset 12.
        transfer(write, raw + 8, 4, 24); check_size(16, 25); shut(26)
    open_file(stage, 0); g.expect_word(3, ENOENT, 27)
    g.li(3, stage); g.li(4, 4); g.call(trunc); g.expect_word(3, ENOENT, 28)
    open_file(live, 0); g.expect(3, 0, 29)
    g.lw(3, fd); g.li(4, 0); g.call(ftrunc); g.expect_word(3, EBADF, 30)
    check_size(16, 31); transfer(read, out, 16, 32)
    for i, word in enumerate([0x48454144, 0, 0, 0x444f4e45]):
        g.lw(9, out + 4 * i); g.expect_word(9, word, 33)
    shut(34)
    g.li(3, 42); g.syscall(3)
    return g.image


def cold_probe(nid):
    """Exercise each new export separately without an existing file or open fd."""
    g = Guest(1)
    stub, = g.imports(0, "sys_fs", [nid])
    g.text(0xd00, "/dev_hdd1/cache/missing")
    g.text(0xd30, "/dev_hdd1/cache/other")
    g.li(3, 3 if nid == FTRUNC else 0xd00)
    g.li(4, 0xd30 if nid == RENAME else 4)
    g.call(stub); g.expect_word(3, EBADF if nid == FTRUNC else ENOENT, 35)
    g.li(3, 42); g.syscall(3)
    return g.image


def restart_test(exe):
    with tempfile.TemporaryDirectory(prefix="nova-index-restart-") as work:
        writer, reader = Path(work) / "writer.elf", Path(work) / "reader.elf"
        writer.write_bytes(make_guest()); reader.write_bytes(make_guest(resume=True))
        for jit in ("0", "1"):
            cache = Path(work) / ("index-" + jit + ".novacache")
            for program in (writer, reader):
                proc = subprocess.run([exe, "--elf", str(program), "--cache", str(cache)],
                                      env=dict(os.environ, NOVA_JIT=jit), capture_output=True,
                                      text=True, timeout=20)
                if proc.returncode or "PPU exit: 42" not in proc.stdout.splitlines():
                    raise RuntimeError(f"{program.name} JIT={jit}: {proc.stdout}{proc.stderr}")


if __name__ == "__main__":
    if sys.argv[1] == "--restart":
        restart_test(sys.argv[2])
    else:
        for export in (RENAME, TRUNC, FTRUNC):
            run_guest(sys.argv[1], cold_probe(export), "nova-index-cold-")
        run_guest(sys.argv[1], make_guest(), "nova-cache-index-")
