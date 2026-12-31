#!/bin/bash
set -euo pipefail
source /work/v54/apps-src/src/env.sh
source /work/v54/owrt/src/use-sdk.sh
X=$PWD/owrt/src
J=$PWD/owrt/small-src-66
DEST=$PWD/owrt/small
mkdir -p "$DEST" "$J/logs"
(cd apps-src/sources && sha256sum -c SHA256SUMS && tar xf busybox-1.37.0.tar.bz2 -C "$J" && tar xf dropbear-2026.95.tar.bz2 -C "$J")
cp "$L"/{flat.ld,flat.py,link.sh} "$J/"
cp /work/v54/ssh-out/dropbear.options.h "$J/localoptions.h"
sed -e 's/HTTPD FEATURE_HTTPD_CGI FEATURE_HTTPD_SETUID FEATURE_HTTPD_CONFIG_WITH_SCRIPT_INTERPR/FEATURE_EDITING FEATURE_TAB_COMPLETION FEATURE_EDITING_FANCY_PROMPT FEATURE_EDITING_WINCH STTY VI FEATURE_VI_COLON FEATURE_VI_SEARCH FEATURE_VI_YANKMARK FEATURE_VI_SET FEATURE_VI_SETOPTS FEATURE_VI_USE_SIGNALS FEATURE_VI_WIN_RESIZE/' \
    -e 's/NC NC_SERVER NC_EXTRA TCPSVD UDPSVD FEATURE_IPV4/CKSUM SHA256SUM CLEAR RESET FEATURE_IPV4 FLOCK LOGGER IP FEATURE_IP_ADDRESS FEATURE_IP_LINK FEATURE_IP_ROUTE FEATURE_IP_NEIGH FEATURE_IP_RULE UDHCPC UDHCPD FEATURE_UDHCPD_WRITE_LEASES_EARLY DUMPLEASES FEATURE_UDHCPC_ARPING IPADDR IPLINK IPNEIGH IPROUTE IPRULE ARP BRCTL FEATURE_BRCTL_FANCY FEATURE_BRCTL_SHOW/' \
    -e '/^p=Path/i v.update(FEATURE_EDITING_MAX_LEN="1024",FEATURE_EDITING_HISTORY="24",FEATURE_VI_MAX_LEN="1024",UDHCP_DEBUG="0",UDHCPC_DEFAULT_SCRIPT="\\\"/lib/netifd/dhcp.script\\\"",UDHCPD_LEASES_FILE="\\\"/tmp/udhcpd.leases\\\"",UDHCPC_SLACK_FOR_BUGGY_SERVERS="80")' \
    -e 's/HUSH_EXPORT HUSH_READONLY/HUSH_EXPORT HUSH_EXPORT_N HUSH_MODE_X HUSH_READONLY/' \
    -e 's/GZIP GUNZIP ZCAT/GZIP GUNZIP ZCAT UNLZMA/' \
    "$L/bconfig.py" > "$J/bconfig.py"
sed -e '/^source .*env.sh/a A=$J; L=$J; B=$J/busybox-1.37.0; T=$DEST; flags="${flags/-marm/-mthumb} -mno-unaligned-access"' "$L/busy.sh" > "$J/busy.sh"
sed -e '/^source .*env.sh/a A=$J; L=$J; T=$DEST; flags="${flags/-marm/-mthumb} -mno-unaligned-access"' -e 's/dropbear dbclient dropbearkey/dropbear/g' "$L/dropbear.sh" > "$J/dropbear.sh"
sed -i '/^source .*env.sh/a source /work/v54/owrt/src/use-sdk.sh' "$J/busy.sh" "$J/dropbear.sh"
(source "$J/busy.sh" config)
python3 -B - "$J" "$DEST" <<'PY'
import sys,re
from pathlib import Path
j,t=map(Path,sys.argv[1:])
text=(j/'busybox-1.37.0/include/applet_tables.h').read_text()
apps=re.findall(r'^"([^"]+)" "\\0"',text,re.M)
print('APPLETS',len(apps),apps)
assert all(s in apps for s in ['sh','tty','stty','vi','sha256sum','flock','logger','ip','udhcpd','unlzma'])
(t/'applets.txt').write_text('\n'.join(apps)+'\n')
PY
(source "$J/dropbear.sh" config)
cp "$DEST"/{busybox.config,dropbear.config.h} /work/v54/owrt/out/
python3 -B "$X/make_usb.py"
