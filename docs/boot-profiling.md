# Boot profiling on Windows

Use Python 3.10+ and a Release build of Nova with Vulkan. Pass an executable, a local disc directory and an unused output path outside version control. The working directory is the executable folder. The command starts an actual emulation session, so use your normal local installation and a trusted input.

```powershell
python -B scripts/profile_boot.py build/NOVA/nova.exe D:/Discs/GameA build/profile.jsonl
python -B scripts/profile_boot.py build/NOVA/nova.exe D:/Discs/GameA build/profile-light.jsonl --light
python -B tests/integration/TestBootProfile.py
```

The tool runs a hidden window with keyboard input, Russian system language and a 500 million instruction budget. It clears inherited NOVA_ options in its child process for consistency. Use `--paced` for the optional SPURS idle pacing policy. A 360 second timeout bounds the run. Use `--timeout N` for 1 to 900 seconds. Exit codes are 0 for success, 1 for a failed guest or process and 124 for timeout. The last record includes the process exit code when available.

* The output contains cumulative counters at scheduler samples and at exit. A scheduler sample usually arrives around every ten seconds. The last sampled step count may lag the exit. HLE counts cover only calls reported by the core in completed intervals above its reporting threshold. The core limits invalid mutex reports.
* `flips` counts display ticks. `withDraws` counts ticks preceded by RSX work. Video or PPU writes can change an image without a draw. Neither counter establishes unique frames or gameplay FPS.
* `firstDrawSec` measures from the first tick to the first tick with a draw. `secondsAfterLastDraw` spans from the last tick with a draw to the last tick seen. These use the core's monotonic clock. `seconds` measures elapsed host time from process startup.
* `uniformTail` counts trailing single-color scanouts after the last nonuniform one. Consecutive solid colors can differ. The trace compares all four channels. The value stays null if no nonuniform scanout has been seen.
* `--light` disables FIFO tracing and the pixel check. FIFO-only metrics become null. Use identical options, machine load and input when comparing builds. Inspect changes in the failure location before interpreting timing differences.

The profiler omits raw output, file paths and images. It can record guest fault addresses and HLE identifiers. Keep local profiles private.
