"""Profile Nova display activity locally without saving guest output or frame contents."""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import re
import subprocess
import threading
from time import monotonic


class Profile:
    def __init__(self, fifo=True):
        self.fifo = fifo
        self.invalid_mutex_reports = 0
        self.flips = self.drawn = self.draws = self.nonuniform = self.presents = 0
        self.first_us = self.last_us = self.last_draw_us = self.first_draw_us = None
        self.last_nonuniform = self.last_draw = self.steps = 0
        self.hle = Counter()
        self.fault = None

    def accept(self, line):
        if line.startswith("NOVA_FRAME_TICK "):
            _, tick, flag = line.split()
            tick = int(tick)
            if flag not in ("0", "1") or (self.last_us is not None and tick < self.last_us):
                raise ValueError("invalid frame tick")
            if self.first_us is None:
                self.first_us = tick
            self.last_us = tick
            self.flips += 1
            if flag == "1":
                self.drawn += 1
                self.last_draw = self.flips
                self.last_draw_us = tick
                if self.first_draw_us is None:
                    self.first_draw_us = tick
        elif line.startswith("vulkan draw "):
            self.draws += 1
        elif line == "vulkan present":
            self.presents += 1
        elif line.startswith("scanout ") and line.endswith("uniform=0"):
            self.nonuniform += 1
            self.last_nonuniform = self.flips + 1  # scanout precedes the tick
        elif line.startswith("HLE interval "):
            for nid, count in re.findall(r" ([a-f0-9]{8})=(\d+)", line):
                self.hle[nid] += int(count)
        elif line.startswith("Scheduler invalid mutex "):
            self.invalid_mutex_reports += 1
        elif line.startswith("Scheduler steps="):
            self.steps = int(line.split()[1].split("=")[1])
            return True
        elif line.startswith("NOVA PS3:"):
            m = re.search(r"PPU thread=(\d+) pc=(\d+) opcode=(\d+) (read|write) ea=(\d+)", line)
            if m:
                self.fault = dict(thread=int(m[1]), pc=hex(int(m[2])), opcode=int(m[3]),
                                  access=m[4], ea=hex(int(m[5])))
            else:
                self.fault = "other guest or host error"
        return False

    def snapshot(self):
        def delta(start):
            return None if start is None else round((self.last_us - start) / 1e6, 4)
        return dict(flips=self.flips, withDraws=self.drawn, fifo=self.fifo,
                    invalidMutexReports=self.invalid_mutex_reports,
                    draws=self.draws if self.fifo else None,
                    presents=self.presents if self.fifo else None,
                    nonuniform=self.nonuniform if self.fifo else None,
                    firstDrawSec=None if not self.drawn else round(
                        (self.first_draw_us-self.first_us) / 1e6, 4),
                    lastSampledSteps=self.steps, displaySpanSec=delta(self.first_us),
                    flipsAfterLastDraw=None if not self.drawn else self.flips-self.last_draw,
                    secondsAfterLastDraw=delta(self.last_draw_us),
                    uniformTail=None if not self.nonuniform else self.flips-self.last_nonuniform,
                    topReportedHle=dict(self.hle.most_common(8)), fault=self.fault)


def run(exe, game, log, timeout, paced, light):
    env = {k: v for k, v in os.environ.items() if not k.startswith("NOVA_")}
    env.update(NOVA_FRAME_STATS="1", NOVA_HLE_PROFILE="1",
               NOVA_WINDOW="hidden", NOVA_LANG="ru", NOVA_KEYBOARD="1",
               NOVA_DISC_BUDGET="500000000")
    if not light:
        env["NOVA_TRACE_FIFO"] = "1"
    if paced:
        env["NOVA_SPURS_PACE_IDLE"] = "1"
    profile = Profile(fifo=not light)
    with log.open("x", encoding="utf-8") as output:
        start = monotonic()

        def emit(event, **extras):
            record = dict(event=event, paced=paced, seconds=round(monotonic()-start, 3),
                          **profile.snapshot(), **extras)
            print(json.dumps(record), file=output, flush=True)
            return record

        with subprocess.Popen([str(exe.resolve()), "--boot", str(game.resolve())],
                              cwd=exe.resolve().parent, env=env, stdin=subprocess.DEVNULL,
                              stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                              creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)) as proc:
            timed_out = threading.Event()

            def stop():
                if proc.poll() is None:
                    timed_out.set()
                    proc.kill()

            timer = threading.Timer(timeout, stop)
            timer.start()
            try:
                emit("start")
                for raw in proc.stderr:
                    if profile.accept(raw.decode("utf-8", "replace").rstrip()):
                        emit("sample")
                code = proc.wait()
            finally:
                timer.cancel()
                timer.join()
                if proc.poll() is None:
                    proc.kill()
            return emit("timeout" if timed_out.is_set() else "exit", code=code)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("game", type=Path)
    parser.add_argument("log", type=Path)
    parser.add_argument("--timeout", type=int, default=360)
    parser.add_argument("--paced", action="store_true")
    parser.add_argument("--light", action="store_true", help="skip per-command FIFO tracing")
    args = parser.parse_args()
    if not args.exe.is_file() or not args.game.is_dir():
        parser.error("expected an executable and a disc directory")
    if args.log.exists():
        parser.error("choose a new log path")
    if not 1 <= args.timeout <= 900:
        parser.error("timeout must be between 1 and 900 seconds")
    result = run(**vars(args))
    print(json.dumps(result, indent=2))
    raise SystemExit(124 if result["event"] == "timeout" else int(result["code"] != 0))
