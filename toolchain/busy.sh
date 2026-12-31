#!/bin/bash
source /work/v54/apps-src/src/env.sh
source "$L/link.sh"
cd "$B"
if ! test -e .config || test "${1:-}" = config; then
make -s ARCH=arm CROSS_COMPILE=arm-linux-gnueabi- allnoconfig > "$A/logs/bconf.log" 2>&1 || report_fail "$A/logs/bconf.log"
python3 "$L/bconfig.py" "$flags --sysroot=$R -isystem $R/include"
make -s ARCH=arm CROSS_COMPILE=arm-linux-gnueabi- oldconfig < <(yes "") > "$A/logs/bconf.log" 2>&1 || report_fail "$A/logs/bconf.log"
fi
grep -E '^CONFIG_(HUSH|SH_IS_HUSH|NOMMU|EXTRA_CFLAGS|STATIC|BUSYBOX|IFCONFIG|WGET|HTTPD)=' .config
make -j6 ARCH=arm CROSS_COMPILE=arm-linux-gnueabi- 'cmd_busybox__=echo "$(core-y) $(libs-y)" > apps.objects && touch $@' busybox_unstripped \
   > "$A/logs/busy.log" 2>&1 || report_fail "$A/logs/busy.log"
linkapp busybox 98304 $(cat apps.objects)
cp .config "$T/busybox.config"
grep 'IF_.*APPLET' include/applets.h | head -4 || :
grep -n 'applet_names' include/applet_tables.h | head || :
ls -lah include/applet*
