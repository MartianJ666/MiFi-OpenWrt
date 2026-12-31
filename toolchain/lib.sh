#!/bin/bash
source /work/v54/apps-src/src/env.sh
cd "$U"
sc="$S/scripts/config"
CONFIG_="" "$sc" --file .config --set-str CROSS_COMPILER_PREFIX "$CROSS_COMPILE" --set-str KERNEL_HEADERS "$A/headers/include" \
 --set-str RUNTIME_PREFIX / --set-str DEVEL_PREFIX / --set-str UCLIBC_EXTRA_CFLAGS "$flags" \
 -e CONFIG_ARM_EABI -d ARCH_HAS_MMU -d ARCH_USE_MMU -d UCLIBC_FORMAT_ELF -e UCLIBC_FORMAT_FLAT -d DOPIC -d HAVE_SHARED \
 -e ARCH_WANTS_LITTLE_ENDIAN -d ARCH_WANTS_BIG_ENDIAN -d UCLIBC_HAS_FPU -e UCLIBC_HAS_FLOATS -e DO_C99_MATH -d UCLIBC_HAS_FENV \
 -e HAS_NO_THREADS -e MALLOC -d MALLOC_SIMPLE -d MALLOC_STANDARD -e UCLIBC_HAS_LFS -e UCLIBC_LINUX_SPECIFIC \
 -e UCLIBC_HAS_PROGRAM_INVOCATION_NAME -e UCLIBC_HAS_GNU_GETOPT -e UCLIBC_HAS_GETOPT_LONG -e UCLIBC_HAS_GLOB \
 -e UCLIBC_HAS_REGEX -e UCLIBC_HAS_FNMATCH -e UCLIBC_HAS_WCHAR -e UCLIBC_HAS_NETWORK_SUPPORT -e UCLIBC_HAS_SOCKET \
 -e UCLIBC_HAS_IPV4 -e UCLIBC_HAS_CRYPT_IMPL -e UCLIBC_HAS_UTMP -e UCLIBC_HAS_GETPT -e UCLIBC_HAS_PTY -e UNIX98PTY_ONLY \
 -d UCLIBC_HAS_IPV6 -d UCLIBC_HAS_RPC -d UCLIBC_HAS_SSP -d UCLIBC_HAS_LOCALE -e UCLIBC_HAS___PROGNAME \
 -e UCLIBC_HAS_LIBRESOLV_STUB -e UCLIBC_HAS_ADVANCED_REALTIME -e UCLIBC_HAS_REALTIME -e UCLIBC_HAS_EPOLL -e UCLIBC_HAS_XATTR
make -s ARCH=arm oldconfig < /dev/null > "$A/logs/conf.log" 2>&1 || report_fail "$A/logs/conf.log"
grep -E 'MMU|^CONFIG_ARM_EABI|^UCLIBC_FORMAT|THREAD|^MALLOC|^KERNEL_HEADERS|^ARCH_WANTS_|EXTRA_CFLAGS|^DO_C99|^CROSS_COMPILER' .config
grep -qx 'UCLIBC_FORMAT_FLAT=y' .config
grep -qx 'CONFIG_ARM_EABI=y' .config
make -j6 ARCH=arm > "$A/logs/libc.log" 2>&1 || report_fail "$A/logs/libc.log"
make -j6 ARCH=arm PREFIX="$R" install_dev > "$A/logs/install.log" 2>&1 || report_fail "$A/logs/install.log"
cp .config "$T/libc.config"
ls -lh "$R/lib/"*{crt*,.a} | head -35
