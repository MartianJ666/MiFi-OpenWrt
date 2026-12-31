#!/bin/sh
# SPDX-License-Identifier: MIT
# Local extraction only. No SDIO writes, firmware upload or radio operation.
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
umask 077
case "$#" in
0) save=0 ;;
1) [ "$1" = "--stage-ram" ] || exit 2; save=1 ;;
*) exit 2 ;;
esac
fail() { echo "AIC_STOP $1" >&2; exit 1; }
check_file() {
    local sum
    sum=$(sha256sum "$1" | cut -d' ' -f1)
    [ "$sum" = "$2" ]
}
board-status | grep -qx 'wifi_sdio=matched' || fail no_pair
[ -c /dev/mtd0ro ] &&
grep -qx 'mtd0: 00800000 00001000 "asr1803-rom"' /proc/mtd || fail flash_identity
[ "$(awk '/^MemFree:/ {print $2}' /proc/meminfo)" -ge 4096 ] || fail low_ram
dest=/lib/firmware/aic8800DC
exec 8>/var/lock/aic-prepare.lock || fail lock
flock -n 8 || fail busy
if [ "$save" = 1 ]; then
    [ ! -e "$dest" ] && [ ! -L "$dest" ] || fail already_staged
fi
work=/lib/firmware/.aic.$$
mkdir "$work" || fail tmpdir
cleanup() {
    if [ -d "$work" ]; then
        rm -f "$work/part" "$work/chunk" "$work"/fmacfw_*_8800dc_h_u02.bin
        rmdir "$work"
    fi
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
dd if=/dev/mtd0ro bs=4096 skip=1344 count=9 2>/dev/null | head -c 35888 > "$work/part" || fail flash_io
check_file "$work/part" cf9f1a1177dccd9c80840b6a2497e091ef9ec64f2bb536d5398dbb14e7f4e426 || fail image_digest
unpack() {
    local file="$work/fmacfw_$1_8800dc_h_u02.bin"
    dd if="$work/part" bs=4 skip="$2" count="$3" of="$work/chunk" 2>/dev/null || fail archive
    unlzma -c "$work/chunk" > "$file" || fail decompression
    [ "$(wc -c < "$file")" -eq "$4" ] && check_file "$file" "$5" || fail item_digest
    echo "AIC_FILE $1 $4 $5"
}
unpack calib 39 4329 32684 4eced16b45fe02fbe4e49444a1c77f8bccc3a19ae5c2b8c7942327083832a3b5
unpack patch 4402 4447 27400 b0bf5a86b456d7a8f705013ad7e0b7ca4701c56caa7104bd4da562b3323cff13
unpack patch_tbl 8883 88 640 64d4daedb2c8269eacdff882bba9ce821131401f9b330a9dd437334e1cfcc7c8
rm -f "$work/part" "$work/chunk" || fail scratch
if [ "$save" = 1 ]; then
    mv "$work" "$dest" || fail stage
    echo "AIC_STAGED ram-only"
fi
echo "AIC_VALID 3 60724"
