#!/bin/bash
# Keep assembly startup and hand-written ARM functions in ARM mode.
set -euo pipefail
source /work/v54/apps-src/src/env.sh
D=$PWD
J=$D/owrt-lean/tlib
mkdir -p "$J"/{logs,sysroot}
test -f "$D/owrt/sdk/headers/include/linux/version.h"
if [ ! -e "$J/headers" ]; then ln -s "$D/owrt/sdk/headers" "$J/headers";fi
mkdir -p "$J/sysroot/include"
cp -a "$J/headers/include/." "$J/sysroot/include/"
if [ ! -f "$J/uClibc-ng-1.0.55/.config" ];then
    (cd apps-src/sources && sha256sum -c SHA256SUMS && tar xf uClibc-ng-1.0.55.tar.xz -C "$J")
    (cd "$J/uClibc-ng-1.0.55" && make -s ARCH=arm defconfig > "$J/logs/defconfig.log" 2>&1)
fi
sed -e 's@^A=\$PWD/apps-work$@A=$PWD/owrt-lean/tlib@' -e 's@^T=\$PWD/apps-out$@T=$PWD/owrt-lean/tlib@' -e 's@^S=\$PWD/cdc-linux$@S=$PWD/owrt/linux-6.6.144@' "$L/env.sh" >"$J/env.sh"
sed -e "s@^source .*/env.sh@source $J/env.sh@" -e '/^cd "\$U"/a flags="${flags/-marm/-mthumb} -mno-unaligned-access"; sed -i "/^cmd_compile[.]S = / { /-marm/! s/\\$/ -marm/; }" Makerules' "$L/lib.sh" >"$J/lib.sh"
(source "$J/env.sh" && test "$R" = "$J/sysroot" && test "$A" = "$J" && test "$T" = "$J")
bash "$J/lib.sh" || { grep -E "Error:|error:|undefined reference" "$J/logs/libc.log" | head -30; exit 1; }
arm-linux-gnueabi-objdump -d "$J/sysroot/lib/crt1.o" | head -35
touch "$J/complete"
