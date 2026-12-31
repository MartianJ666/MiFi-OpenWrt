"""Minimal OpenWrt 24.10 userspace on Linux/ARMv7-R. Generate only templates."""
from pathlib import Path
import shutil,hashlib,os,subprocess,sys
D=Path('/work/v54');A=D/'owrt';S=A/'src';T=A/'out';K=A/'kbuild'
F=A/'fs';F.mkdir(exist_ok=True)
conf=(K/'.config').read_text()
root=['dir /dev 0755 0 0','nod /dev/console 0600 0 0 c 5 1','nod /dev/kmsg 0600 0 0 c 1 11','nod /dev/null 0666 0 0 c 1 3']
for path in ('proc sys sbin bin usr usr/bin usr/sbin etc etc/config etc/init.d etc/rc.d etc/board.d lib lib/functions lib/netifd lib/netifd/proto lib/netifd/wireless lib/firmware var var/run var/run/ubus var/lock var/log tmp root root/.ssh etc/dropbear opt').split():
    root.append('dir /%s %s 0 0'%(path,'0700' if path.startswith('root') or path=='etc/dropbear' else '1777' if path=='tmp' else '0755'))
def add(name,p,mode='0755'):
    assert p.is_file(),str(p)
    root.append(f'file /{name} {p} {mode} 0 0')
def file(name,contents,mode='0644'):
    p=F/name.replace('/','_')
    data=contents if type(contents)==bytes else (contents.rstrip()+'\n').encode()
    p.write_bytes(data);add(name,p,mode)
def link(name,dest):root.append(f'slink /{name} /{dest} 0777 0 0')
for path,size in [('etc/dropbear/host',83),('root/.ssh/authorized_keys',81)]:
    file(path,hashlib.shake_256(('nz-placeholder-'+path).encode()).digest(size),'0600')
add('init',T/'owinit')
add('sbin/usbssh',T/'usbssh')
add('sbin/board-status',S/'board-status.sh')
add('sbin/board-enable',S/'board-enable.sh')
add('sbin/aic-prepare',S/'aic-prepare.sh')
multicall=os.environ.get('NZ_MULTICALL','1')=='1'
if multicall:add('bin/owcli',T/'owcli')
for pkg in ('ubusd','ubus','uci','procd','netifd','jshn','logread','logd'):
    name=('bin/' if pkg in ['ubus','jshn','logread'] else 'sbin/')+pkg
    if multicall and pkg in ('ubus','uci','jshn','logread'):
        assert (T/pkg).read_bytes()==(T/'owcli').read_bytes()
        link(name,'bin/owcli')
    else:add(name,T/pkg)
for exe in ['busybox','dropbearmulti','applets.txt']:
    where=A/'small' if (A/'small'/exe).exists() else D/'ssh-out'
    shutil.copyfile(where/exe,T/exe)
    if exe!='applets.txt':add('bin/'+exe,T/exe)
for applet in (T/'applets.txt').read_text().splitlines():
    if applet!='busybox':link('bin/'+applet,'bin/busybox')
link('bin/dropbear','bin/dropbearmulti')
file('etc/passwd','root:x:0:0:root:/root:/bin/sh\nubus:x:81:81:ubus:/var/run/ubus:/bin/false\nnobody:x:65534:65534:nobody:/:/bin/false')
file('etc/group','root:x:0:\ntty:x:5:\nubus:x:81:\nnogroup:x:65534:')
file('etc/shells','/bin/sh')
file('etc/hosts','127.0.0.1 localhost asr1803')
file('etc/profile','export PATH=/bin:/sbin:/usr/bin:/usr/sbin HOME=/root TMPDIR=/tmp\nexport PS1="root@asr1803:\\w# "\numask 077')
file('etc/config/network',"config interface 'loopback'\n\toption device 'lo'\n\toption proto 'static'\n\toption ipaddr '127.0.0.1'\n\toption netmask '255.0.0.0'\n")
file('etc/config/system',"config system 'main'\n\toption hostname 'asr1803'\n\toption timezone 'UTC'")
file('etc/openwrt_release',"""DISTRIB_ID='OpenWrt'
DISTRIB_RELEASE='24.10.8'
DISTRIB_REVISION='custom-asr1803'
DISTRIB_TARGET='asr1803/r5'
DISTRIB_ARCH='arm_cortex-r5_nommu'
DISTRIB_DESCRIPTION='OpenWrt 24.10.8 ASR1803 custom port'
DISTRIB_TAINTS='custom nommu'""")
file('etc/openwrt_version','24.10.8-asr1803')
root.extend(['dir /usr/lib 0755 0 0','dir /tmp/sysinfo 0755 0 0','dir /var/state 0755 0 0'])
file('tmp/sysinfo/board_name','lbf,asr1803-n10')
file('usr/lib/os-release','NAME="OpenWrt"\nVERSION="24.10.8"\nID=openwrt\nVERSION_ID="24.10.8"\nPRETTY_NAME="OpenWrt 24.10.8 ASR1803 R5"\nBUILD_ID="custom-asr1803"\nOPENWRT_BOARD="asr1803/r5"\nOPENWRT_RELEASE="OpenWrt 24.10.8 ASR1803 custom port"')
link('etc/os-release','usr/lib/os-release')
file('etc/init.d/ubus','#!/bin/sh\ncase "$1" in running) test -S /var/run/ubus/ubus.sock ;; status) ubus call service list \'{"name":"ubus"}\' ;; *) echo "ubus is supervised by PID 1" >&2; exit 1 ;; esac','0755')
file('etc/inittab','::sysinit:/etc/init.d/rcS S boot\n::shutdown:/etc/init.d/rcS K shutdown')
file('sbin/hotplug-call','#!/bin/sh\nexit 0','0755')
add('etc/rc.d/S03usb',S/'usb.sh')
add('etc/rc.d/S05base',S/'rcboot.sh')
for name,cmd,extra in [
    ('network','/sbin/netifd -S','reload_service() { ubus call network reload; }'),
    ('log','/sbin/logd -S 32',''),
    ('usb-ssh','/sbin/usbssh --ncm',''),
    ('usb-dhcp','/bin/udhcpd -f -S -a 120 /etc/udhcpd-usb.conf','')
]:
    guard='ip addr show usb0 | grep -q "192[.]168[.]180[.]1/30" || return 1' if name.startswith('usb-') else ':'
    file('etc/init.d/'+name,'''#!/bin/sh /etc/rc.common
USE_PROCD=1
start_service() {
    %s
    procd_open_instance main
    procd_set_param command %s
    procd_set_param respawn 30 3 3
    procd_close_instance
}
%s'''%(guard,cmd,extra),'0755')
file('etc/udhcpd-usb.conf','''interface usb0
start 192.168.180.2
end 192.168.180.2
max_leases 1
min_lease 60
auto_time 0
option subnet 255.255.255.252
option lease 600
lease_file /tmp/udhcpd.leases
pidfile /var/run/udhcpd-usb.pid''')
release=A/'release/package'
for name in ['ifup','ifstatus','devstatus']:
    add('sbin/'+name,release/'network/config/netifd/files/sbin'/name)
link('sbin/ifdown','sbin/ifup')
root.extend(['dir /usr/share 0755 0 0','dir /usr/share/libubox 0755 0 0','dir /lib/config 0755 0 0'])
jshn=(A/'upstream/libubox/sh/jshn.sh').read_text()
jshn=jshn.replace('let "${JSON_PREFIX}$1 += 1" "$2 = ${JSON_PREFIX}$1"',r'''local _inc
	_json_get_var _inc "$1"
	_inc=$(( _inc + 1 ))
	_json_set_var "$1" "$_inc"
	_set_var "$2" "$_inc"''')
assert 'let "' not in jshn
file('usr/share/libubox/jshn.sh',jshn)
add('lib/config/uci.sh',release/'system/uci/files/lib/config/uci.sh','0644')
add('lib/functions/service.sh',release/'base-files/files/lib/functions/service.sh','0644')
network=(release/'base-files/files/lib/functions/network.sh').read_text()
network=network[:network.index('\t__tmp="$(jsonfilter')]+'''    __tmp="$(printf '%s' "$__NETWORK_CACHE" | jshn --nz-iface "$2" "$3")"
    [ -n "$__tmp" ] || { unset "$1"; return 1; }
    export -- "$1=$__tmp"
'''+network[network.index('\n}\n'):]
assert 'jsonfilter' not in network
file('lib/functions/network.sh',network)
for name,source in [('lib/functions.sh','base-files/files/lib/functions.sh'),('lib/functions/procd.sh','system/procd/files/procd.sh'),('etc/rc.common','base-files/files/etc/rc.common'),('usr/share/libubox/jshn.sh','libs/libubox/files/jshn.sh')]:
    p=release/source
    if name.startswith('usr/share/'):continue
    if name=='lib/functions/procd.sh':
        # BusyBox hush only supports single-digit file descriptor redirections.
        data=p.read_text().replace('flock -n 1000 &> /dev/null','flock -n 9 >/dev/null 2>&1').replace('exec 1000>','exec 9>').replace('flock 1000','flock 9')
        for what in ('_procd_trigger_open','_procd_data_open'):
            for op in '+-':
                data=data.replace(f"let '{what} = {what} {op} 1'", f"{what}=$(( {what} {op} 1 ))")
        data=data[:data.index('\t[ "$instance" = "*" ] || instance=')]+'''    json_init
    json_add_string name "$service"
    local request
    request="$(json_dump)"
    json_cleanup
    ubus call service list "$request" | jshn --nz-service "$service" "$instance" | grep -qx true
}

'''+data[data.index('_procd_kill() {'):]
        data=data[:data.index('\tdata=$(_procd_ubus_call list | jsonfilter')]+'''    local request
    request="$(json_dump)"
    json_cleanup
    data=$(ubus call service list "$request" | jshn --nz-service "$service" "$instance")
    case "$?" in 3) echo "inactive"; return 3 ;; 2) echo "invalid response"; return 2 ;; esac
    if [ -z "$data$instance" ]; then echo "active with no instances"; return 0; fi
    for state in $data; do
'''+data[data.index('\t\tn_total=$((n_total + 1))'):]
        assert 'jsonfilter' not in data
        file(name,data,'0644')
        continue
    if p.exists():add(name,p)
# gen_init_cpio uses the source mtime for regular files. Copy the input
# set into one deterministic staging area without touching upstream trees.
epoch=int(os.environ.get('SOURCE_DATE_EPOCH','1798502400'))
stage=A/'packed';stage.mkdir(exist_ok=True)
for i,line in enumerate(root):
    if not line.startswith('file '):continue
    parts=line.split()
    p=stage/('%03d'%i)
    shutil.copyfile(parts[2],p)
    os.utime(p,(epoch,epoch))
    parts[2]=str(p)
    root[i]=' '.join(parts)
(K/'init.list').write_text('\n'.join(root)+'\n')
shutil.copyfile(K/'init.list',T/'init.list')
print('initramfs items',len(root))
