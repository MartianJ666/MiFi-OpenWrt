#!/bin/bash
source /work/v54/apps-src/src/env.sh
source "$L/link.sh"
cd "$A/dropbear-2026.95"
cp "$L/localoptions.h" .
if ! test -f Makefile || test "${1:-}" = config; then
  export CC=arm-linux-gnueabi-gcc AR=arm-linux-gnueabi-ar RANLIB=arm-linux-gnueabi-ranlib
  export CFLAGS="$flags --sysroot=$R -isystem $R/include" LTM_CFLAGS="$flags --sysroot=$R -isystem $R/include"
  export LDFLAGS="-B$R/lib/ -L$R/lib -static -no-pie"
  ac_cv_func_fork=no ac_cv_func_vfork=yes ac_cv_func_vfork_works=yes ac_cv_func_fork_works=no \
  ./configure --build=x86_64-linux-gnu --host=arm-linux-gnueabi --enable-static --disable-zlib --disable-pam --disable-harden \
      --disable-syslog --disable-shadow --disable-wtmp --disable-wtmpx --disable-utmp --disable-utmpx --disable-lastlog \
      --disable-loginfunc --disable-pututline --disable-pututxline --enable-bundled-libtom >"$A/logs/dropconf.log" 2>&1 || report_fail "$A/logs/dropconf.log"
fi
grep -iE 'fork|shadow|uClibc|getrandom' config.h
cat > sim.mk <<'EOF'
include Makefile
.PHONY: arm-objects
arm-objects: $(HEADERS) $(MULTIOBJS) $(LIBTOM_DEPS) Makefile
	@echo $(MULTIOBJS) $(LIBTOM_LIBS) > sim.objects
EOF
make -j6 -f sim.mk PROGRAMS="dropbear dbclient dropbearkey" MULTI=1 arm-objects >"$A/logs/drop.log" 2>&1 || report_fail "$A/logs/drop.log"
linkapp dropbearmulti 131072 $(cat sim.objects)
cp config.h "$T/dropbear.config.h"
