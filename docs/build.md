# 构建未配对的 N10 模板

参考环境为 x86_64 Ubuntu 24.04、Python 3.12、GCC 13.3 和 binutils 2.42，交叉编译前缀 `arm-linux-gnueabi-`。构建使用非 root 账号。建议预留 5 GiB 可用空间。请把项目放在支持符号链接和大小写区分的 Linux 文件系统里。

## 准备环境

以 Ubuntu 为例，需要主机构建工具、软浮点 ARM 工具链、设备树编译器和压缩库。具备这些依赖时可以跳过安装。

```sh
sudo apt-get install build-essential gcc-arm-linux-gnueabi binutils-arm-linux-gnueabi \
  device-tree-compiler flex bison bc gawk rsync perl patch tar xz-utils bzip2 \
  libssl-dev libelf-dev libzstd1 python3 ca-certificates
```

## 校验仓库和依赖

```sh
python3 -IB scripts/check.py
python3 -IB scripts/sources.py ../asr-cache --fetch
python3 -IB scripts/sources.py ../asr-cache
```

只有 `--fetch` 主动下载文件。也可以按 [sources.lock.json](../sources.lock.json) 的文件名和哈希提前备好归档。若镜像不可达，请从上游获取相同归档并核对哈希。已经存在但校验失败的文件不会被覆盖。不要把缓存目录放进 Git 仓库。

## 从空目录交叉编译

```sh
python3 -IBu build.py ../asr-cache ../asr-output --compare
```

输出目录必须尚不存在，路径只含 ASCII 字母、数字、下划线、点、斜线和连字符。构建先核对所有依赖，再解包、打补丁、交叉编译用户态和内核、构建驱动，最后按 [reference.json](../reference.json) 对比文件。全程无需接板。构建脚本可离线运行。

| 输出 | 用途 |
| --- | --- |
| `out/Image` | 含未配对 initramfs 的 ARM 内核 |
| `out/bench.dtb` | LBF1A_N10 设备树 |
| `out/kernel.config`、`out/Module.symvers` | 内核配置及参考模块符号 |
| `out/nz-io2.ko`、`out/nz-thermal.ko` | 板级外设、温度初始化 |
| `out/cfg80211.ko`、`out/nz_bsp.ko`、`out/nz-net.ko` | 签名监管数据库支持、无线 BSP 和实验网卡驱动 |
| `out/nz-wlan.ko`、`out/nz-notify.ko` | 固件通信模板和中断测试 |
| `out/n10-wpa-sta`、`out/n10-wpa-dual` | 精简 wpa_supplicant，分别编入客户端和客户端加热点功能。双功能构建不代表可以同时开启两种模式 |
| `out/n10-wifi`、`out/n10-link` | 接口检查与被动接收统计、限定在板上局域网地址的测试页 |
| `result.json` | 每个参考输出的长度、SHA-256 和匹配标记 |
| `kernel.log`、`radio.log` | 首次内核构建和替换网卡模块后的链接记录 |

编译器版本、时间戳及源码版本都会影响二进制。`--compare` 要求所有参考文件完全一致。省略该选项时仍会生成对照报告。调试时保留失败目录，修正后使用新的输出路径。不要直接安装这些产物，详见[恢复边界](recovery.md)。

[返回首页](../README.md)
