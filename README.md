# pixyctl

A system-tray application for the eMeet Pixy webcam (USB `328f:00c0`). It puts a tray icon in
your panel with a menu for pan/tilt/zoom, auto-tracking, gesture control, audio mode,
auto-privacy, and anti-flicker.

The camera exposes two control planes and pixyctl drives both directly, with no external tools:

- Pan/tilt/zoom and anti-flicker are standard UVC controls, set through V4L2 ioctls on
  `/dev/video0`.
- Tracking, gesture, audio, and auto-privacy are proprietary features, set by writing 32-byte
  HID reports to the camera's `/dev/hidrawN` node.

## Origin

This was written based on the `cam_ptz.sh` script from
[nick0413/Emeet_pixy_for_linux](https://github.com/nick0413/Emeet_pixy_for_linux).

## Requirements

- A C++23 compiler (tested with clang 22)
- `libsystemd` (sd-bus, used by sdtray), found via `pkg-config`
- A desktop with a StatusNotifierItem host (KDE, GNOME with an SNI extension, sway/waybar, XFCE)
- [`just`](https://github.com/casey/just) for the build recipes
- [`nfpm`](https://github.com/goreleaser/nfpm) to build distro packages (optional)

## Build

Clone with submodules, or initialise them after the fact:

```sh
git clone --recurse-submodules <url>
# or, in an existing checkout:
git submodule update --init --recursive
```

Then:

```sh
just         # list recipes
just build   # build build/pixyctl
just run     # build and run
just compdb  # write compile_commands.json for clangd
just format
```

## Access

Reading `/dev/video0` needs membership in the `video` group; writing to the HID node normally
needs root. The included udev rule grants the logged-in user access to both interfaces for this
specific camera, so pixyctl can run without root. It is installed by the packages; to set it up
from a source checkout:

```sh
sudo cp packaging/70-pixyctl.rules /usr/lib/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

Then replug the camera (or let the trigger re-apply the rule).

## Usage

Run `pixyctl` (or launch "Pixy Control" from the application menu). The tray menu holds:

- **Move** — left/right/up/down in 10° steps, and center (home position)
- **Zoom** — zoom in/out in steps of 10
- **Tracking** — idle, track, privacy
- **Gesture control** — On/Off
- **Audio** — noise cancel, live, original
- **Auto-privacy** — off, 10s, 30s, 60s
- **Anti-flicker** — off, 50 Hz, 60 Hz
- **Status** — shows the current pan/tilt/zoom
- **Quit**

On startup the menu reflects the camera's current state: tracking, gesture, audio and
auto-privacy are read back over HID, and anti-flicker over V4L2, so the ticked entries match the
device rather than showing assumed defaults.

Left-clicking the icon reports the current position; the scroll wheel over the icon zooms. If an
action fails — camera unplugged, permission denied — the error is shown as a desktop
notification.

## Layout

```
src/Camera.{hpp,cpp}   camera control: V4L2 ioctls + HID reports
src/Main.cpp           the tray icon and menu, built with sdtray
third_party/sdtray/    the sdtray tray library (git submodule)
packaging/             desktop entry, udev rule, post-install script
nfpm.yaml              package manifest
justfile               build, run, package recipes
cam_ptz.sh             the original shell script this was translated from
```
