# MiFi-OpenWrt

**Author · MartianJ** · [GPL-2.0-only and MIT](LICENSING.md)

[中文](README.md) · [Hardware](docs/hardware.md) · [Build](docs/build.md) · [Verification](docs/verification.md)

An experimental Linux port for the ASR1803 Cortex-R5, with a small OpenWrt 24.10.8 userspace. One LBF1A_N10 board with 32 MiB RAM and 8 MiB SPI NOR has booted independently after a power cycle. Linux 6.6.144 runs without an MMU. A paired host can reach Dropbear through a USB CDC ACM transport. The board runs procd, ubus, netifd, UCI and a 107-applet BusyBox.

The SDIO host enumerates both AIC8800DW functions. Firmware startup, version requests and three hardware interrupts have been verified on the board. Wi-Fi association, routing, AP operation and repeater mode are unverified. Optional peripherals currently require host-assisted setup after a reboot.

**Source preview.** Build outputs use placeholders for device identity. Never flash them directly. This tree excludes manufacturer firmware, device-specific data, SSH credentials and installation or recovery software. The root filesystem lives in RAM. Please read the [recovery notes](docs/recovery.md) and [licensing notes](LICENSING.md).

Run `python3 -IB scripts/check.py` offline to verify the snapshot. Use an unprivileged Linux account and the [listed build dependencies](docs/build.md) for a full build.

```sh
python3 -IB scripts/sources.py ../asr-cache --fetch
python3 -IBu build.py ../asr-cache ../asr-output --compare
```

This is an independent project. It is not endorsed by OpenWrt or the hardware vendors.
