#!/bin/bash
# Static relink of the existing BusyBox and Dropbear objects in a separate folder.
set -euo pipefail
source /work/v54/apps-src/src/env.sh
source "$L/link.sh"
D=$PWD
J=$D/owrt/small-src-66
A=$D/owrt-lean/tlib/objects
T=$D/owrt-lean/tlib/small
R=$D/owrt-lean/tlib/sysroot
test -f "$D/owrt-lean/tlib/complete"
cc="arm-linux-gnueabi-gcc --sysroot=$R -isystem $R/include"
mkdir -p "$A" "$T"
cp "$D/owrt/small/applets.txt" "$T/"
flags="${flags/-marm/-mthumb} -mno-unaligned-access -Wl,--pic-veneer"
cd "$J/busybox-1.37.0"
linkapp busybox 98304 $(cat apps.objects)
cd "$J/dropbear-2026.95"
linkapp dropbearmulti 131072 $(cat sim.objects)
cd "$A"
for name in owinit usbssh; do
    source="$D/owrt/src/$name.c"
    if [ "$name" = usbssh ];then source="$D/owrt/obj/$name.c";fi
    $cc $flags -std=gnu11 -Wall -Wextra -c "$source" -o "$name.o"
    linkapp "$name" 98304 "$name.o"
done
sha256sum "$T"/{busybox,dropbearmulti,owinit,usbssh}
stat -c "%n %s" "$T"/{busybox,dropbearmulti,owinit,usbssh}
arm-linux-gnueabi-objdump -d "$A/owinit.elf" | grep -A5 '^.*<____uClibc_main_from_arm>:$' || :
