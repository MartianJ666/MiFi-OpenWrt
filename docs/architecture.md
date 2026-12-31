# 启动与硬件初始化

## 从上电到登录

```text
板载 SPI NOR
  └─ 原厂引导和板级入口
       └─ Linux 6.6.144 + LBF1A_N10 DTB
            └─ initramfs /init
                 └─ procd (PID 1)
                      ├─ ubusd、netifd、logd
                      └─ usbssh → Dropbear ← 已配对主机的 CDC ACM 连接
```

实板从板载存储启动，启动时不依赖电脑上传内核。原厂引导和配对后的板级入口保留在实验设备上。这个仓库从 Linux 源码和设备树开始构建，输出不含该入口。公开的 SSH 配置只保留定长占位数据，没有默认账号密码或通用登录密钥。

[early init](../userspace/owinit.c) 准备文件系统后执行 `procd`。[启动脚本](../userspace/rcboot.sh)将串口桥交给 procd 监督。CDC ACM 在主机上表现为串口，每次使用一个会话。串口没有交互式裸 shell，主机和设备通过约定的传输格式承载 SSH。

## 内存与体积

- [设备树](../linux/lbf1a-n10.dts)描述从 `0x06000000` 开始的 32 MiB 内存窗口。顶端保留 DMA、启动参数和 ramoops 空间。
- [ARMv7-R 移植](../linux/r5.patch)适配 Cortex-R5、中断、计时与 USB。[NOMMU 补丁](../linux/nommu-mm.patch)处理释放映射时的范围更新。此补丁仅在本移植的内核版本上做过验证。
- [bFLT 转换工具](../toolchain/flat.py)处理静态链接程序的重定位。用户态使用 uClibc-ng，尽量以 Thumb 构建。八个 OpenWrt 命令共享一个多入口程序。
- 无 MMU 时，连续内存会先于总空闲内存耗尽。实验会话设置 `vm.nr_trim_pages=0` 缓解碎片。当前冷启动默认仍为 1。测试时同时观察 `/proc/buddyinfo` 和 `/proc/meminfo`。
- 系统运行于 RAM。未集成 LuCI、opkg、持久化 overlay 或完整无线网络管理服务。

## 外设和无线

[分项初始化驱动](../linux/nz-bringup.c)使主机能够在 USB 管理口就绪后逐项启用设备。主机核对硬件状态后再加载 RAM 中的模块。温度、无线供电等板级模块有独立的前置条件。USB 控制台已经自启动，其余外设尚未全部纳入开机流程。

[SDH1 主机驱动](../linux/sdhci-nz.c)处理控制器复位丢失供电选择的现象。设备树的保守初始频率和总线宽度不能代表实测传输状态。无线测试按需切换到四线 13 MHz，结束后验证时钟恢复。

[固件通信模块](../linux/modules/nz-wlan.c)要求匹配的本机固件和校验值。功能 2 收到前 143 次应答，从第 144 次起功能 1 接收应答。主机在两个功能上检查待收数据。后续[中断测试](../linux/modules/nz-notify.c)使用标准 SDIO IRQ。

[网卡适配脚本](../linux/wifi/macport.py)在本地处理锁定版本的参考源。它假定无线芯片已经启动，保留内核的签名监管数据库要求。预览版不提供无线二进制、板卡专有校准数据或自动上电流程。

在已完成板级初始化的系统上，`n10-wifi status` 检查 `wlan0` 是否为客户端接口。开启该接口后，`n10-wifi receive` 通过 nl80211 在 1、6、11 信道被动接收，只返回近期记录数量和信道位图。位 0、1、2 分别对应这三个信道。检查后可用 `ip link set wlan0 down` 关闭接口。

两种 wpa_supplicant 均通过 nl80211 操作网卡。测试页 `n10-link` 需要预先配置 `wlan0` 的局域网地址和私有的 `/tmp/n10-ap` 目录。它只监听 `192.168.181.1:80`，只接受来自 `192.168.181.2` 的请求，不读取网页文件，也不执行外部命令。访问首页后点击确认，程序把 `http.state` 从 1 更新为 2 并退出。地址分配和热点管理由独立进程负责。

[返回首页](../README.md)
