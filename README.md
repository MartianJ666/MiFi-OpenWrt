# MiFi-OpenWrt

|　ASR1803 · Cortex-R5 · NOMMU　|　[GPL-2.0-only 与 MIT](LICENSING.md)

[English](README.en.md) · [硬件实测](docs/hardware.md) · [从源码构建](docs/build.md) · [启动流程](docs/architecture.md) · [验证记录](docs/verification.md)

在一张 **ASR1803 / LBF1A_N10** 随身 Wi-Fi 主板上运行 Linux 和精简的 OpenWrt 用户空间。板上有 32 MiB DDR 和 8 MiB SPI NOR，CPU 是没有 MMU 的 Cortex-R5。

这张板已经能断电后独立启动，使用 USB 串口上的公钥 SSH 登录，运行 `procd`、`ubus`、`netifd`、UCI 和 107 个 BusyBox 命令。无线芯片已能启动固件并用硬件中断回应版本查询。

**Wi-Fi 两种模式已分别在实板上跑通。** 手机能连上板子发出的 WPA2 热点，打开板载网页并返回确认。板子也能连接手机的开放热点，收到 DHCP 应答。无线模块仍需在启动后由主机载入 RAM。尚未验证加密网络客户端、互联网转发或中继。

> 开发预览 · 非官方移植 · 只提供源码
>
> 本项目不提供通刷包。构建结果保留密钥和无线固件校验占位符，不能直接写入 Flash。断电后 RAM 里的配置和临时模块都会丢失。请先阅读[备份与恢复边界](docs/recovery.md)。

## 这张板上跑了什么

| 部分 | 已确认的结果 |
| --- | --- |
| 处理器和系统 | ARMv7-R NOMMU，Linux 6.6.144，OpenWrt 24.10.8 组件，静态 bFLT 程序 |
| 启动和管理 | 保留原厂引导，板载启动，USB CDC ACM，Dropbear 公钥登录 |
| 存储 | 8 MiB 全片回读核对通过。本次更新 420 个 4 KiB 扇区，共 1,720,320 字节 |
| 板级设备 | GPIO、六路灯输出回读、RTC、温度、PMIC、电源键按下与释放、USB 供电状态和只读 NOR |
| 无线 | AIC8800DW H_U02，SDIO 双功能，四线 13 MHz。实测固件通信、IRQ、网卡注册、被动接收及手机通过热点双向传输 |
| 暂未覆盖 | 完整路由业务、蜂窝通信、持久化配置、多板兼容性 |

## 快速检查

在仓库根目录执行。只需 Python 3.11 或更高版本，无需开发板或网络。

```sh
python3 -IB scripts/check.py
```

仓库包含 Linux 内核补丁、板级驱动、OpenWrt 用户空间适配和构建脚本。完整的上游源码单独下载。以下命令在准备好[交叉编译环境](docs/build.md)后执行，使用 17 个[锁定版本的上游源码包](sources.lock.json)。缓存与生成文件都放在仓库外。

```sh
python3 -IB scripts/sources.py ../asr-cache --fetch
python3 -IBu build.py ../asr-cache ../asr-output --compare
```

在断网的 Ubuntu 24.04 环境中，使用预先核对过的归档从空目录构建，27 个输出与未配对的参考产物逐一匹配。[验证记录](docs/verification.md)列出了编译对比和实板测试的区别。

全程使用GPT-6.3-Astra，感谢Tibo这几天天天重置不需要担心额度。Readme中除了这句话以外也都是Astra写的

## 从哪里读代码

- [ARMv7-R 补丁](linux/r5.patch)和 [NOMMU 内存映射修正](linux/nommu-mm.patch)负责内核适配。
- [设备树](linux/lbf1a-n10.dts)、[SDH1 主机驱动](linux/sdhci-nz.c)和[分项初始化](linux/nz-bringup.c)描述板级硬件。
- [PID 1](userspace/owinit.c)、[根文件系统](userspace/rootfs.py)和[多命令程序](userspace/lean/multicall.py)展示如何精简用户空间。
- [无线固件通信](linux/modules/nz-wlan.c)、[中断验证](linux/modules/nz-notify.c)和[网卡适配](linux/wifi/macport.py)负责 SDIO 到网络接口的通信。
- [无线管理程序构建](userspace/wpa.sh)、[被动接收检查](userspace/n10-wifi.c)和[本地测试页](userspace/n10-link.c)用于验证无线链路。

项目与 OpenWrt、ASR、AIC 及设备制造商没有官方隶属或背书关系。文件授权和外部依赖见[许可说明](LICENSING.md)。请勿在 issue 中上传 Flash 备份、密钥、原厂固件或未脱敏日志。
