# Guest USB keyboard (limited US 101-key support)

The official ClassiCube PS3 build b234c4f selects the null audio backend.
Its [window initializer and event loop](https://github.com/ClassiCube/ClassiCube/blob/b234c4f/src/ps3/Window_PS3.c)
instead directly call the keyboard initialization, raw-code selection,
configuration, connection info, read, and key conversion functions of
`sys_io`. A linked symbol alone does not establish that a game run reached it.

NOVA implements those calls plus `ioKbEnd`. Headless runs normally report
zero attached keyboards. On Windows `NOVA_USB_KEYBOARD=1` explicitly
connects a US virtual keyboard on port zero; it samples only the focused
NOVA Vulkan window's **own thread input state**. When unfocused it sends a
neutral state, not another application's input. No global keyboard hooks,
input logging, on-disk history, or background capture are used. This is
separate from `NOVA_KEYBOARD`, which maps selected buttons to a gamepad.
The Windows hardware route is not covered by the automated Linux checks.

The supported mode is changed character events with raw HID usage codes or
limited US ASCII conversion. Latin letters, shifts, Caps Lock, digits, US
punctuation, navigation and function keys are supported. Sampling cannot
capture a complete press/release between polls, and does not implement OS
repeat, packet read mode, IME, alternate layouts or guest LED control. Those
extra guest exports are not registered as successful.

Validation covers independent concurrent port state, disconnect/reconnect,
invalid buffers, byte order, and consumption of held keys. The same original
PPC64 ELF is booted through the CLI (no device → exit 42) and through the
loader with a test keyboard (raw A → ASCII a → exit 43). It is not a claim of
a ClassiCube menu, live physical keypress or measured game FPS.

## ClassiCube's legacy gamepad query

The same PS3 event loop calls `ioPadGetInfo` and inspects the one-byte
status of each port before calling `ioPadGetData`. It is **not**
`ioPadGetInfo2` (the latter has 32-bit status words). The old layout is
specified by [PSL1GHT's pad header](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/include/io/pad.h)
and the NID by its [libio exports](https://github.com/ps3dev/PSL1GHT/blob/master/ppu/sprx/libio/exports.h).
NOVA reports connected ports only, without consuming the separate Info2
assignment notification. The 127-entry vendor and product tables contain
big-endian USB IDs when known. XInput and the keyboard pad have no such
identity in NOVA and report zero rather than impersonating a controller.
The optional Linux backend uses SDL's [vendor](https://wiki.libsdl.org/SDL2/SDL_GameControllerGetVendor)
and [product](https://wiki.libsdl.org/SDL2/SDL_GameControllerGetProduct) queries.

An original guest instruction sequence exercises the same status-before-data
decision on connection and disconnection. The SDL test uses a virtual
controller; neither test establishes hardware input or that ClassiCube reached
this event loop.

### Headless Windows check

In a Windows build, `ctest -R "^(pad|keyboard.*)$" --output-on-failure`
runs the normal pad/keyboard checks and the guest in both CPU modes. The ELF
has three distinct outcomes: no keyboard → 42; attached with raw A → 43;
attached, unfocused and neutral → 44. The Windows-only CTests enable the
real host backend for the last case in a fresh console process that creates
no windows. They do not capture another application's keys, change focus,
inject global input or require a physical controller.
