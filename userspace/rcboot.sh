#!/bin/sh
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
say() { echo "NZBOOT $*" >/dev/kmsg; }
say "rcS pid1=$(cat /proc/1/comm) kernel=$(uname -r)"
say "hostname=$(uci get system.main.hostname) network=$(uci get network.loopback.ipaddr)"
ubus -t 3 call service add '{"name":"usbssh","instances":{"main":{"command":["/sbin/usbssh"],"respawn":[30,2,4]}}}'
say "usbssh rc=$?"
/etc/init.d/network start
say "netifd rc=$?"
/etc/init.d/log start
say "logd rc=$?"
sleep 1
if test -d /sys/class/net/usb0 && ip addr show usb0 | grep -q '192.168.180.1/30'; then
    touch /tmp/udhcpd.leases
    /etc/init.d/usb-dhcp start
    say "udhcpd rc=$?"
    /etc/init.d/usb-ssh start
    say "usb-ssh rc=$?"
fi
say "objects=$(ubus -t 3 list | tr '\n' ' ')"
say "loopback=$(ubus -t 3 call network.interface.loopback status | grep '\"up\"' | head -1)"
say "rcS_done"
