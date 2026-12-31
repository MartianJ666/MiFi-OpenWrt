#!/bin/sh
# Local inventory. No driver binding, pin switching or active probes.
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
echo "kernel=$(uname -r)"
echo "pid1=$(cat /proc/1/comm)"
if [ -e /proc/device-tree/lbf,virtual-peripherals ]; then echo "synthetic=1"; else echo "synthetic=0"; fi
awk '$1=="MemTotal:"{print "ram_kib=" $2} $1=="MemFree:"{print "free_kib=" $2}' /proc/meminfo
for sub in net mmc_host rtc leds hwmon power_supply input udc; do
    printf '%s=' "$sub"
    for entry in /sys/class/$sub/*; do [ -e "$entry" ] && printf '%s ' "${entry##*/}"; done
    echo
done
printf 'mtd='
if [ -r /proc/mtd ]; then awk -F: '/^mtd[0-9]+:/ {printf "%s ", $1}' /proc/mtd; fi
echo
first= second= count=0
for path in /sys/bus/sdio/devices/*; do
    [ -e "$path/uevent" ] || continue
    id=$(sed -n 's/^SDIO_ID=//p' "$path/uevent")
    echo "sdio=${path##*/} $id"
    count=$((count+1))
    case "$path:$id" in
        *:1:C8A1:C08D) first=${path%:1} ;;
        *:2:C8A1:C18D) second=${path%:2} ;;
    esac
done
state=other
if [ "$count" = 0 ]; then state=absent
elif [ -n "$first" ] && [ "$first" = "$second" ]; then state=matched
elif [ -n "$first$second" ]; then state=incomplete; fi
echo "wifi_sdio=$state"
if [ -d /sys/class/net/wlan0 ]; then echo "wlan0=registered"; else echo "wlan0=absent"; fi
echo "taint=$(cat /proc/sys/kernel/tainted)"
