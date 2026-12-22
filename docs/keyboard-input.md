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
