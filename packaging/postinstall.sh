#!/bin/sh
# Reload udev so the eMeet Pixy access rule applies without a reboot or replug.
set -e

if command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules || true
    udevadm trigger --subsystem-match=hidraw --subsystem-match=video4linux || true
fi

exit 0
