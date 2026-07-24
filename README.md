# pixyctl

A system-tray application for the eMeet Pixy webcam (USB `328f:00c0`). It puts a tray icon in your
panel with a menu for pan/tilt/zoom, tracking, gesture control, audio mode, auto-privacy, and
anti-flicker. It drives the camera directly over V4L2 and HID, with no external tools.

## Features

- Pan, tilt, and zoom, with a center/home command
- Auto-tracking and privacy modes
- Gesture control toggle
- Audio mode: noise cancel, live, or original
- Auto-privacy with a configurable timeout
- Anti-flicker (50/60 Hz)
- The menu reflects the camera's real state on startup — every setting is read back from the
  device, so the ticked entries match reality instead of assumed defaults
- Left-click the icon to see the current position; scroll over it to zoom
- Failures (camera unplugged, permission denied) are shown as desktop notifications
- Runs without root, using a bundled udev rule

## Installation

Download a package for your distribution from the
[releases page](https://github.com/YesserLab/pixyctl/releases):

```sh
# Debian / Ubuntu
sudo apt install ./pixyctl_1.0.0_amd64.deb

# Fedora / RHEL / openSUSE
sudo dnf install ./pixyctl-1.0.0-1.x86_64.rpm

# Arch / Manjaro
sudo pacman -U pixyctl-1.0.0-1-x86_64.pkg.tar.zst
```

Each package installs the `pixyctl` binary, a desktop entry, and a udev rule that grants the
logged-in user access to the camera's video and HID nodes (so pixyctl runs without root), then
reloads udev. Replug the camera after installing so the rule applies.

## Usage

Run `pixyctl`, or launch "Pixy Control" from your application menu. The tray menu holds:

- **Move** — left/right/up/down in 10° steps, and center (home position)
- **Zoom** — zoom in/out in steps of 10
- **Tracking** — idle, track, privacy
- **Gesture control** — on/off
- **Audio** — noise cancel, live, original
- **Auto-privacy** — off, 10s, 30s, 60s
- **Anti-flicker** — off, 50 Hz, 60 Hz
- **Status** — shows the current pan/tilt/zoom
- **Quit**

Left-clicking the icon reports the current position; the scroll wheel over the icon zooms.

## Building from source

Requirements:

- A C++23 compiler (tested with clang 22)
- `libsystemd` (sd-bus), found via `pkg-config`
- A desktop with a StatusNotifierItem host (KDE, GNOME with an SNI extension, sway/waybar, XFCE)
- [`just`](https://github.com/casey/just) for the build recipes
- [`nfpm`](https://github.com/goreleaser/nfpm) to build distribution packages (optional)

Clone with submodules (pixyctl uses [sdtray](https://github.com/YesserLab/sdtray) as a submodule):

```sh
git clone --recurse-submodules https://github.com/YesserLab/pixyctl.git
# or, in an existing checkout:
git submodule update --init --recursive
```

Then:

```sh
just         # list recipes
just build   # build build/pixyctl (-O3, LTO, stripped)
just run     # build and run
just package # build deb/rpm/archlinux packages into dist/
just compdb  # write compile_commands.json for clangd
just format
```

A source build doesn't install the udev rule, so set it up once to run without root:

```sh
sudo cp packaging/70-pixyctl.rules /usr/lib/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

Then replug the camera.

## Layout

```
src/Camera.{hpp,cpp}   camera control: V4L2 ioctls + HID reports
src/Main.cpp           the tray icon and menu, built with sdtray
third_party/sdtray/    the sdtray tray library (git submodule)
packaging/             desktop entry, udev rule, post-install script
nfpm.yaml              package manifest
justfile               build, run, package recipes
```

## Acknowledgements

Based on the `cam_ptz.sh` script from
[nick0413/Emeet_pixy_for_linux](https://github.com/nick0413/Emeet_pixy_for_linux), which
reverse-engineered the camera's HID protocol.
