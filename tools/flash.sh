#!/usr/bin/env bash
# Waits until the badge is in bootloader mode, makes sure that it is a CH582 and then
# writes the firmware. Needs wchisp and access to the USB device, see 50-led-badge.rules.
#
#   tools/flash.sh info          only reads the chip
#   tools/flash.sh FIRMWARE.bin
set -euo pipefail

firmware=${1:-}
if [ -z "$firmware" ]; then echo "Usage: $0 info | FIRMWARE.bin"; exit 2; fi
if [ "$firmware" != info ] && [ ! -s "$firmware" ]; then echo "No such file: $firmware"; exit 2; fi
command -v wchisp >/dev/null || { echo "wchisp is missing: https://github.com/ch32-rs/wchisp"; exit 1; }

in_bootloader() {
    local id
    for id in /sys/bus/usb/devices/*/idProduct; do
        [ "$(cat "$id" 2>/dev/null)" = 55e0 ] || continue
        case "$(cat "${id%idProduct}idVendor" 2>/dev/null)" in 4348|1a86) return 0 ;; esac
    done
    return 1
}

echo "Plug in the badge, switch it on and hold KEY2 until a single pixel is on, that takes about 3 s."
echo "The first time, or if nothing happens: hold KEY2 and short C3 for a moment."
echo "Waiting, stop with Ctrl+C."
until in_bootloader; do sleep 0.2; done
sleep 0.5

info=$(wchisp --usb info 2>&1) || { echo "$info"; echo "Can not read the chip, nothing changed."; exit 1; }
echo "$info"
grep -q 'Chip: CH582\[' <<<"$info" || { echo "This is not a CH582, nothing changed."; exit 1; }
[ "$firmware" = info ] && exit 0

wchisp --usb config reset
wchisp --usb flash "$firmware"
echo "Done, the badge restarts."
