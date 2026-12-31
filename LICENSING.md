# MiFi-OpenWrt 许可说明

Copyright (c) 2026 MartianJ

本项目由 MartianJ 维护。下表适用于本仓库的原创部分。每个文件已有的 SPDX、版权声明和上游许可继续有效。

| 文件范围 | 许可证 |
| --- | --- |
| `linux/` 下的内核补丁、驱动、设备树、内核配置和无线适配代码 | [GPL-2.0-only](LICENSE) |
| `build.py`、`scripts/`、`toolchain/`、`linux/drivers.sh` 中独立的编译、转换和检查工具 | [MIT](LICENSES/MIT.txt) |
| `userspace/` 下原创的用户态程序、启动脚本和构建工具 | [MIT](LICENSES/MIT.txt) |
| README、`docs/`、构建清单和仓库元数据中的原创内容 | [MIT](LICENSES/MIT.txt) |

内核补丁和适配脚本里引用的上游代码仍按各自的许可分发。将独立工具用于编译不会改变输入源码或产物的许可。这张表按文件划分适用范围，不能任选一种许可重新授权整个项目。

## 上游依赖

- Linux 6.6.144 的补丁保留原有作者和版权声明。构建时提取的 SHA-256 辅助函数保留 Linux 源文件的许可声明。
- OpenWrt 24.10.8 配方决定用户空间依赖的版本。各组件、BusyBox 1.37.0、uClibc-ng 1.0.55 和 Dropbear 2026.95 沿用各自的上游许可。
- `userspace/wpa.sh` 使用 OpenWrt 对应版本的 hostapd 源码包构建 wpa_supplicant，并链接 libnl-tiny。上游程序和库各自保留原有许可。
- 无线适配基于 friendlyarm/aic8800 的 `17b18a83234641f792113ebe5ccbdfef9799d702` 提交，按需提取 C 文件和头文件，排除固件数组。签名监管数据库来自 wireless-regdb 2026.09.03。

下载地址、归档名称和 SHA-256 见 [sources.lock.json](sources.lock.json)。分发编译结果前，请核对各组件的许可和对应源码要求。仓库不提供厂商固件、校准数据、商业工具或实板配对材料。

## English

Original Linux kernel and board support code, including the Wi-Fi adaptation, is licensed under [GPL-2.0-only](LICENSE). Original standalone tools (`build.py`, `scripts/`, `toolchain/` and `linux/drivers.sh`), userspace code, documentation and repository metadata are licensed under [MIT](LICENSES/MIT.txt). Existing file notices and upstream licenses continue to apply to the respective material. This repository contains components under different licenses.

[返回首页](README.md)
