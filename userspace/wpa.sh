#!/bin/bash
# SPDX-License-Identifier: MIT
# The source archive is pinned to package/network/services/hostapd in OpenWrt 24.10.8.
set -euo pipefail
source /work/v54/apps-src/src/env.sh
source /work/v54/owrt/src/use-sdk.sh
source "$L/link.sh"
A=/work/v54/owrt-n10-wpa
NL=/work/v54/owrt/upstream/libnl-tiny
mkdir -p "$A"
cd "$A"
archive=hostapd-2024.09.15~5ace39b0.tar.zst
cat > "$archive"
echo "43187d1ddd923970ef3821a0fe267880c2483f6f1a5acd0dd2d7906661ab1372  $archive" | sha256sum -c -
case "$1" in sta|dual) ;; *) exit 2;; esac
work=$(mktemp -d "$A/$1.XXXXXXXX")
python3 -I -B - "$archive" "$work" <<'PY'
import sys, ctypes as ct, io, tarfile
from pathlib import Path, PurePosixPath
archive,root=map(Path,sys.argv[1:])
lib=ct.CDLL('libzstd.so.1')
lib.ZSTD_decompress.argtypes=[ct.c_void_p,ct.c_size_t,ct.c_void_p,ct.c_size_t]
lib.ZSTD_decompress.restype=ct.c_size_t
data=archive.read_bytes()
buf=ct.create_string_buffer(48 << 20)
n=lib.ZSTD_decompress(buf,len(buf),data,len(data))
assert 0<n<len(buf)
with tarfile.open(fileobj=io.BytesIO(buf[:n]),mode="r:") as ar:
    for m in ar:
        if not m.isfile():continue
        p=PurePosixPath(m.name)
        assert not p.is_absolute() and '..' not in p.parts and p.parts[0]==archive.name[:-8]
        d=root.joinpath(*p.parts[1:])
        d.parent.mkdir(parents=True,exist_ok=True)
        d.write_bytes(ar.extractfile(m).read())
PY
cd "$work/wpa_supplicant"
T=$A/$1
mkdir -p "$T" "$work/nl"
flags="${flags/-marm/-mthumb} -mno-unaligned-access -Wl,--pic-veneer -fno-strict-aliasing -ffile-prefix-map=$work=. -ffile-prefix-map=$NL=libnl-tiny -flto=4 -fno-fat-lto-objects"
for file in "$NL"/*.c; do
  $cc $flags -D_GNU_SOURCE -I"$NL/include" -c "$file" -o "$work/nl/$(basename "$file" .c).o"
done
cat > .config <<EOF
CONFIG_DRIVER_NL80211=y
CONFIG_LIBNL_TINY=y
CONFIG_TLS=internal
CONFIG_CRYPTO=internal
CONFIG_INTERNAL_LIBTOMMATH=y
CONFIG_BACKEND=file
CONFIG_L2_PACKET=linux
CONFIG_NO_CONFIG_WRITE=y
CONFIG_NO_CONFIG_BLOBS=y
CONFIG_NO_GITVER=y
CONFIG_NO_ROAMING=y
CONFIG_NO_TKIP=y
CONFIG_NO_WMM_AC=y
CONFIG_NO_ROBUST_AV=y
CONFIG_NO_RRM=y
CONFIG_NO_STDOUT_DEBUG=y
CONFIG_NO_VLAN=y
CONFIG_NO_RADIUS=y
CONFIG_NO_ACCOUNTING=y
CONFIG_NO_LOAD_DYNAMIC_EAP=y
CONFIG_OS=unix
CONFIG_ELOOP=eloop
CONFIG_NO_WPA_MSG=y
CFLAGS += -I$NL/include -DCONFIG_LIBNL20 -D_GNU_SOURCE -DNO_DAEMONIZE -DNO_EXEC
EOF
if test "$1" = dual; then echo CONFIG_AP=y >> .config; fi
# Use upstream objects, then the same static NOMMU linker as the other board applications.
cat >> Makefile <<'EOF'
n10-objs: $(OBJS)
	@printf '%s\n' $(OBJS) > n10.objects
EOF
export CC="$cc" CFLAGS="$flags" PKG_CONFIG=false
make -s -j5 n10-objs
mapfile -t objs < n10.objects
linkapp wpa_supplicant 98304 "${objs[@]}" "$work"/nl/*.o
sha256sum "$T/wpa_supplicant"
