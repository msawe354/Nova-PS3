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
