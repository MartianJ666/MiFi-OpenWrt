#!/bin/sh
# Optional composite gadget. The usual device tree keeps g_serial.
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
case " $(cat /proc/cmdline) " in
    *" nz.usb=ncm "*) ;;
    *) exit 0 ;;
esac
base=/sys/kernel/config/usb_gadget
g="$base/nz"
recover_acm() {
    echo NZ_NCM_FAIL >/dev/kmsg
    if test -e "$g/UDC"; then
        if test -n "$(cat "$g/UDC")"; then echo '' >"$g/UDC"; fi
        rm -f "$g/configs/c.1/ncm.usb0" "$g/configs/c.1/acm.usb0"
        rmdir "$g/configs/c.1" "$g/functions/ncm.usb0" "$g/functions/acm.usb0" "$g/strings/0x409" "$g"
    fi
    echo Y > /sys/module/g_serial/parameters/enable
    exit 1
}
mount -t configfs configfs /sys/kernel/config || recover_acm
set -- /sys/class/udc/*
test "$#" -eq 1 && test -d "$1" || recover_acm
controller=$(basename "$1")
mkdir "$g" || recover_acm
cd "$g" || recover_acm
echo 0x1d6b > idVendor && echo 0x0104 > idProduct &&
echo 0x0200 > bcdUSB && echo 0x0100 > bcdDevice &&
echo 0xef > bDeviceClass && echo 2 > bDeviceSubClass && echo 1 > bDeviceProtocol &&
mkdir strings/0x409 && echo 'OpenWrt lab' >strings/0x409/manufacturer &&
echo 'ASR1803 ACM + NCM' >strings/0x409/product &&
echo 'LBF1AN10-R5-01' >strings/0x409/serialnumber &&
mkdir functions/acm.usb0 && mkdir functions/ncm.usb0 &&
echo 02:18:03:00:00:01 > functions/ncm.usb0/dev_addr &&
echo 02:18:03:00:00:02 > functions/ncm.usb0/host_addr &&
echo 1 >functions/ncm.usb0/qmult && mkdir configs/c.1 &&
ln -s "$g/functions/acm.usb0" configs/c.1/acm.usb0 &&
ln -s "$g/functions/ncm.usb0" configs/c.1/ncm.usb0 &&
echo "$controller" > UDC || recover_acm
cat >> /etc/config/network <<'EOF'

config interface 'usb'
    option device 'usb0'
    option proto 'static'
    option ipaddr '192.168.180.1'
    option netmask '255.255.255.252'
    option force_link '1'
EOF
echo NZ_NCM_READY >/dev/kmsg
