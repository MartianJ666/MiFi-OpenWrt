#!/bin/bash
# Run inside the new build directory created by build.py.
set -euo pipefail
D=$PWD
source "$D/apps-src/src/env.sh"
B=$D/owrt
X=$B/src
K=$B/kbuild
P=$B/linux-6.6.144
W=$D/wifi
O=$D/out
patch -d "$P" --batch --forward -p1 < "$X/r5.patch"
patch -d "$P" --batch --forward -p1 < "$X/nommu-mm.patch"
source "$X/drivers.sh"
cp "$X/n10.config" "$K/.config"
cp "$X/n10.config" "$B/out/kernel.config"
"$P/scripts/config" --file "$K/.config" --set-str INITRAMFS_SOURCE "$K/init.list" \
    --set-str UNUSED_KSYMS_WHITELIST "$X/exports"
bash "$X/sdk.sh"
bash "$D/owrt-lean/src/libthumb.sh"
bash "$D/owrt-lean/src/appsmini.sh"
python3 -B -u "$D/owrt-lean/src/multicall.py" teight
A=$D/owrt-lean/app-teight
cp "$A/out"/{owinit,usbssh,procd,ubusd,ubus,netifd,logd,logread,jshn,uci,busybox,dropbearmulti,applets.txt} "$O/"
cp "$A/kbuild/init.list" "$K/init.list"
for db in regulatory.db regulatory.db.p7s; do
    # The reference initramfs staged both signed database files at epoch zero.
    touch -d '@0' "$W/regdb/$db"
    printf 'file /lib/firmware/%s %s/regdb/%s 0644 0 0\n' "$db" "$W" "$db" >> "$K/init.list"
done
dtc -I dts -O dtb "$X/lbf1a-n10.dts" -o "$O/bench.dtb"
cp "$D/modules"/{nz-actions.h,nz-io2.c,nz-board.h,nz-wlan.c,nz-notify.c,nz-thermal.c,nz-radiopwr.c,nz-sdlink.c} "$P/drivers/misc/"
printf '\nobj-m += nz-io2.o\n' >> "$P/drivers/misc/Makefile"
DNET=$P/drivers/net/wireless
printf '\nobj-y += nz-aic-lab/\n' >> "$DNET/Makefile"
python3 -B "$W/src/port.py" "$W" "$DNET/nz-aic-lab"
python3 -B - "$P" <<'PY'
from pathlib import Path
import sys
root = Path(sys.argv[1])
# Use the same Linux helper as the unpaired module. Keep the source notices.
src = (root / 'lib/crypto/sha256.c').read_text()
core = src[:src.index('#include')] + src[src.index('static const u32 SHA256_K'):src.index('static void sha256_transform_blocks')]
core = core.replace('get_unaligned_be32((__u32 *)input + I)', '__builtin_bswap32(((const u32 *)input)[I])')
mod = root / 'drivers/misc/nz-wlan.c'
assert mod.read_text().count('/* N10_HASH_CODE */') == 1
mod.write_text(mod.read_text().replace('/* N10_HASH_CODE */', core + '\n'))
def insert(name, key, extra):
    p = root / name
    text = p.read_text()
    assert text.count(key) == 1
    p.write_text(text.replace(key, key + extra))
insert('usr/initramfs_data.S', '__irf_start:\n', '.zero 0x40000 /* IO2 alignment for the fixed boot slots */\n')
insert('net/wireless/reg.c', '\t\t\tregdb = db;\n\t\t\trestore = context && query_regdb(context);',
       '\n\t\t\tpr_info("NZ_REGDB_ACCEPTED %zu\\n", fw->size);')
PY
make -s -C "$P" O="$K" -j5 olddefconfig
grep -qx '# CONFIG_MMU is not set' "$K/.config"
for term in NZ_R5_LAB=y BINFMT_FLAT=y CFG80211=m CFG80211_REQUIRE_SIGNED_REGDB=y CFG80211_USE_KERNEL_REGDB_KEYS=y; do
    grep -qx "CONFIG_$term" "$K/.config"
done
make -s -C "$P" O="$K" -j5 Image modules > "$D/kernel.log" 2>&1 || report_fail "$D/kernel.log"
cp "$K/arch/arm/boot/Image" "$K/Module.symvers" "$O/"
cp "$K/.config" "$O/kernel.config"
strip_module() {
    arm-linux-gnueabi-strip --strip-debug -o "$O/$1.ko" "$(find "$K" -name "$1.ko" -type f)"
}
for mod in cfg80211 nz-io2 nz_bsp; do strip_module "$mod"; done
# Keep the reference BSP and exports. The replacement is for an already booted radio.
fdrv=$DNET/nz-aic-lab/aic8800_fdrv
cp -a "$fdrv" "$W/reference"
cp "$W/src/macbus.inc" "$D/modules/"
python3 -B "$W/src/macport.py" "$W/reference" "$fdrv" "$D/modules"
printf 'obj-m += nz-wlan.o nz-notify.o nz-thermal.o nz-radiopwr.o nz-sdlink.o\n' >> "$P/drivers/misc/Makefile"
make -s -C "$P" O="$K" -j5 Image modules > "$D/radio.log" 2>&1 || report_fail "$D/radio.log"
cmp "$O/Image" "$K/arch/arm/boot/Image"
for mod in nz-net nz-wlan nz-notify nz-thermal nz-radiopwr nz-sdlink; do
    strip_module "$mod"
    arm-linux-gnueabi-nm -u "$O/$mod.ko" | awk '{print $NF}' | sort -u > "$O/$mod.imports"
    awk '$3=="vmlinux" || $3~/\/(nz_bsp|cfg80211)$/ {print $2}' "$O/Module.symvers" | sort -u > "$D/exports"
    comm -23 "$O/$mod.imports" "$D/exports" > "$D/$mod.missing"
    test ! -s "$D/$mod.missing" || { cat "$D/$mod.missing"; exit 2; }
done
# Keep the optional radio tools outside the boot image.
(
    source "$X/use-sdk.sh"
    source "$L/link.sh"
    A=$D/owrt-n10-cli
    T=$O
    mkdir -p "$A"
    cd "$A"
    for tool in n10-wifi n10-link; do
        cp "$X/$tool.c" .
        $cc $flags -std=gnu11 -Wall -Wextra -Werror -c "$tool.c" -o "$tool.o"
        linkapp "$tool" 65536 "$tool.o"
    done
)
for mode in sta dual; do
    bash "$X/wpa.sh" "$mode" < "$W/hostapd.tar.zst"
    cp "$D/owrt-n10-wpa/$mode/wpa_supplicant" "$O/n10-wpa-$mode"
done
wc -c "$O/Image" "$O/bench.dtb"
