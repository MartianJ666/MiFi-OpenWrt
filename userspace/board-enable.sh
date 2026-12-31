#!/bin/sh
# SPDX-License-Identifier: MIT
# Available only on the explicit, opt-in diagnostics tree.
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
where=/sys/bus/platform/devices/bringup
[ -r "$where/targets" ] || { echo 'No bringup controller on this profile' >&2; exit 3; }
[ "$#" -le 1 ] || exit 2
case "$1" in
    ''|status) cat "$where/targets"; exit $? ;;
    gpio|leds|rtc|temp|nor|pmic|sdio) ;;
    *) echo 'Choose status, gpio, leds, rtc, temp, nor, pmic or sdio' >&2; exit 2 ;;
esac
if grep -qx "$1 bound 0" "$where/targets"; then
    echo "$1 already bound"
    exit 0
fi
printf '%s\n' "$1" > "$where/enable" || { cat "$where/targets" >&2; exit 1; }
grep -x "$1 bound 0" "$where/targets" || exit 1
