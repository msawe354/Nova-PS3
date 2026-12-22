# Optional SDL2 output

Configure with `-DNOVA_SDL_AUDIO=ON` and SDL2 (2.0.4+ with pkg-config).
With `NOVA_AUDIO` unset Nova does not open a host audio device. Set
`NOVA_AUDIO=sdl` to play guest PCM on the default SDL2 output. On Windows
`NOVA_AUDIO=1` still uses WaveOut; on other platforms a build with this
option selects SDL2. A missing device makes the guest port start fail rather
than reporting successful playback.

- `NOVA_SDL_AUDIO_DEVICE`: optional exact SDL2 playback device name.
- `NOVA_SDL_QUEUE_BLOCKS`: maximum queued blocks, 2..48 (default 12).
  Each block contains 256 stereo frames at 48 kHz: about 5.33 ms. This
  bounds Nova's software queue, not total device latency.
- The mixer submits signed 16-bit stereo samples. SDL is asked for that
  logical format; the host may still convert to the physical device format.
- A slow output drops *new* blocks at the cap instead of blocking emulation
  or growing its queue indefinitely. A stopped/empty device can output
  silence; this does not establish crackle-free playback on all systems.

`ctest -R sdl_audio` checks a real SDL2 file-output device using generated
stereo guest-ring data, a slow device under queue pressure, and failure with
an unavailable driver. No audio hardware, proprietary files or game were
used for these tests. The file driver is a test oracle, not the normal output.
No SDL code or binaries are bundled. See SDL's
[device API](https://wiki.libsdl.org/SDL2/SDL_OpenAudioDevice),
[queue API](https://wiki.libsdl.org/SDL2/SDL_QueueAudio) and
[license](https://www.libsdl.org/license.php).

Playback deadlines are serviced during finite guest waits even if nobody
subscribed to audio notifications. An open PPC64 ELF writes one full-scale
left-channel impulse, unsubscribes, waits on an unrelated queue, then exits.
The SDL capture checks that exactly one such sample was played, not just that
the program exited successfully. An active device does not make a deadlocked
guest runnable or invent a wake-up event.

When the guest explicitly quits audio after stopping/closing all its ports,
the SDL backend gives its already accepted software queue a bounded opportunity
to drain before closing the device. The bound is the queued byte duration
(48 kHz, 16-bit stereo) plus 32 ms, capped by the configured queue limit.
Hot submission, shutdown with an active port, and abort/destruction do not
wait for playback. This is not a speaker latency or hardware-clock guarantee.

With the optional mounted-movie fixture enabled, `mounted_movie_sdl` boots the
same original disc through the frontend and records SDL's file-output device.
All 135 non-silent blocks, including the last, must match the source PCM in
order. Whole silence blocks emitted by the file device between submissions
are not counted as music; every source block in this particular fixture has
a nonzero tone. See [the SDL queued-byte API](https://wiki.libsdl.org/SDL2/SDL_GetQueuedAudioSize)
and [device closure semantics](https://wiki.libsdl.org/SDL2/SDL_CloseAudioDevice).
