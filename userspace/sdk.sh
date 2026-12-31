#!/bin/bash
# A private OpenWrt SDK built with the running kernel's own UAPI version.
set -euo pipefail
source /work/v54/apps-src/src/env.sh
D=$PWD
B=$PWD/owrt
J=$B/sdk
mkdir -p "$J"/{logs,headers} "$B/sysroot"
if ! test -e "$J/complete"; then
    (cd apps-src/sources && sha256sum -c SHA256SUMS && tar xf uClibc-ng-1.0.55.tar.xz -C "$J")
    make -s -j6 -C "$B/linux-6.6.144" O="$B/header-build" headers_install INSTALL_HDR_PATH="$J/headers" >"$J/logs/install-headers.log" 2>&1 || report_fail "$J/logs/install-headers.log"
    mkdir -p "$B/sysroot/include"
    cp -a "$J/headers/include/." "$B/sysroot/include/"
    (cd "$J/uClibc-ng-1.0.55" && make -s ARCH=arm defconfig > "$J/logs/defconfig.log" 2>&1) || report_fail "$J/logs/defconfig.log"
    sed -e 's@^A=\$PWD/apps-work$@A=$PWD/owrt/sdk@' -e 's@^T=\$PWD/apps-out$@T=$PWD/owrt/sdk@' \
      -e 's@^S=\$PWD/cdc-linux$@S=$PWD/owrt/linux-6.6.144@' -e 's@^R=\$A/sysroot$@R=$PWD/owrt/sysroot@' "$L/env.sh" >"$J/env.sh"
    sed "s@^source .*/env.sh@source $J/env.sh@" "$L/lib.sh" >"$J/lib.sh"
    (source "$J/env.sh" && test "$R" = "$D/owrt/sysroot" && test "$A" = "$D/owrt/sdk")
    bash "$J/lib.sh"
    test -s "$B/sysroot/lib/libc.a"
    test -s "$B/sysroot/lib/crt1.o"
    grep '^#define LINUX_VERSION_CODE 394896$' "$B/sysroot/include/linux/version.h"
    touch "$J/complete"
fi
cp "$J/libc.config" "$B/out/libc.config"
cd "$D"
bash "$B/src/small.sh"
