#!/bin/sh
set -eu
cd "$(dirname "$0")"
if python3 -c 'import serial' >/dev/null 2>&1; then
    exec python3 scripts/usb_ui.py "$@"
fi
if [ -x "$HOME/.platformio/penv/bin/python" ]; then
    exec "$HOME/.platformio/penv/bin/python" scripts/usb_ui.py "$@"
fi
printf 'pyserial gerekli: python3 -m pip install pyserial\n' >&2
exit 1
