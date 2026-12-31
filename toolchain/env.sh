#!/bin/bash
set -euo pipefail
cd /work/v54
test "$(id -u)" != 0
A=$PWD/apps-work
L=$PWD/apps-src/src
T=$PWD/apps-out
O=$PWD/apps-kbuild
S=$PWD/owrt/linux-6.6.144
R=$A/sysroot
U=$A/uClibc-ng-1.0.55
B=$A/busybox-1.37.0
Y=$A/lua-5.4.8/src
export HOME=$A ARCH=arm CROSS_COMPILE=arm-linux-gnueabi-
export KBUILD_BUILD_TIMESTAMP='2026-12-29 00:00:00 +0000' KBUILD_BUILD_USER=lab KBUILD_BUILD_HOST=arm32 SOURCE_DATE_EPOCH=1798502400 KBUILD_BUILD_VERSION=1
export ZERO_AR_DATE=1 LC_ALL=C TZ=UTC
cpu="-mcpu=cortex-r5 -mfloat-abi=soft -marm -mword-relocations"
flags="$cpu -Os -fno-pie -fno-pic -ffunction-sections -fdata-sections -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables"
cc="arm-linux-gnueabi-gcc --sysroot=$R -isystem $R/include"
report_fail() { tail -55 "$1"; exit 1; }
