# 从万象奥科资料补齐汐境 OS 开发环境

目标为 RK3506G2、HD-RK3506-EVM、NAND，用户空间为 ARM32 hard-float。本文按万象奥科的[资料下载](https://vanxoak.yuque.com/wb353n/hd-rk3506-evm/rkyv9axouy325rbk)、[交叉编译环境搭建](https://vanxoak.yuque.com/wb353n/hd-rk3506-evm/aln4ux6hkgxqds97)和[SDK 编译](https://vanxoak.yuque.com/wb353n/hd-rk3506-evm/or02zhrg3shiycuf)整理。

| 目标 | 需要准备 | 首次操作 |
| --- | --- | --- |
| 只写普通 .gapp 应用，含澪音 | 独立 Buildroot 工具链 + 下文列出的三项 SDK 内容 | 走路线 A。只交叉编译 libpng 和 LVGL |
| 修改桌面、驱动或云游戏串流进程 | 完整厂商 SDK | 走路线 B。使用 SDK 自己的编译环境 |
| 已经有该板型的 Buildroot 编译输出 | 现有 BSP | 跳到路线 B 的「复用编译结果」，无需重复下载 |

## 找对文件

打开厂商「资料下载」，按核心板型号、存储类型和底板选择 Linux 6.1 v1.2.0 IoT/EVM 资料。检查文件名里的日期和版本。下面是本项目使用过的文件及本地计算的 SHA-256，厂商更新后可能变化。只用官方渠道取得的可信文件。哈希仅用于核对版本和完整性。

在 Ubuntu 22.04 x86_64 或 WSL2 的 Ubuntu 22.04 中操作。下载目录可在 Windows 分区，工具链和 BSP 解压到 Linux 文件系统的英文无空格目录。解压和编译都用普通用户。先按厂商文档准备主机依赖，应用路线另需 Bash、Python 3、GNU tar、xz-utils、patch、CMake 3.13+、Make、GCC、binutils 和 coreutils。

使用系统包管理器准备好依赖后，进入已克隆的汐境 OS 仓库根目录。将 `DL` 改为实际下载目录，只运行所选路线需要的校验。路径与哈希对应本次参考版本。

```bash
export U="$PWD"
DL="$HOME/Downloads"
top=rk3506_linux6.1_sdk_v1.2.0_iot_evm
bsp="$DL/${top}_20261127_MD5_2c8fff6cfde01edb973487b1b8c76273.tar.gz"
tc="$DL/arm-buildroot-linux-gnueabihf_sdk-buildroot.tar.gz"
echo "3d60018097db31731c3e73a9dbdb162dcc9266f6daccb8e9de7d968e65834bd8  $bsp" | sha256sum -c -
# 仅路线 A 需要独立工具链
echo "1552b344b099850d4ea17704f910e297b99e276a74bac5b692c1b703a8bf4293  $tc" | sha256sum -c -
```

遇到 FAILED 先停止，检查下载是否完整及版本是否相同。厂商例文中的压缩包名和解压目录可能更早。可用 `tar -tzf "$bsp" | head` 检查顶层目录。

## 路线 A · 只编译应用

参考独立工具链包含 GCC 12.4.0 和 LVGL 8.4。汐境 OS 插件需要带厂商补丁的 LVGL 9.1，直接链接 sysroot 的 liblvgl.so 会与桌面不匹配。

### 1. 安装独立工具链

全新安装时执行以下命令。已有已重定位的工具链，直接设置 `G2_HOST`，不要覆盖原目录或再次移动它。

```bash
export G2_HOST="$HOME/arm-buildroot-linux-gnueabihf_sdk-buildroot"
tar -xzf "$tc" -C "$HOME"
"$G2_HOST/relocate-sdk.sh"
"$G2_HOST/bin/arm-linux-gcc" -dumpmachine
"$G2_HOST/bin/arm-linux-gcc" -dumpfullversion
"$G2_HOST/bin/arm-linux-gcc" -print-sysroot
```

预期为 `arm-buildroot-linux-gnueabihf`、`12.4.0` 和该工具链内的 sysroot。应用脚本使用绝对路径调用编译器，无需 source environment-setup。

### 2. 从原包只解出三项

本次从原包提取的三项合计约 **60 MiB**，另需独立工具链和临时编译空间。若手头没有原包，仍需从厂商下载完整压缩包，或从已有的同版 SDK 复制这三个路径，保持层级。已有完整解压目录时，只需把 G2_SDK 指向它。请使用独立目录，避免把后续完整 BSP 覆盖在精简目录之上。

```bash
mkdir -p "$HOME/sdk/app-input"
tar -xzf "$bsp" -C "$HOME/sdk/app-input" \
  "$top/buildroot/dl/lvgl/lvgl-9.1.tar.gz" \
  "$top/buildroot/dl/libpng/libpng-1.6.42.tar.xz" \
  "$top/buildroot/package/lvgl/lvgl/9.1"
export G2_SDK="$HOME/sdk/app-input/$top"
```

### 3. 生成应用链接库和头文件

```bash
cd "$U"
bash tools/prepare-app.sh
export G2_APP_SDK="$U/build/app-sdk"
unset G2_SDK
python3 glass.py build example/counter
python3 glass.py check example/counter/build/local.demo.counter-1.2.0.gapp
python3 glass.py build apps/mira
python3 glass.py check apps/mira/build/glass.mira-0.1.5.gapp
```

[准备脚本](../tools/prepare-app.sh)在临时目录处理源码，使用 23 个厂商补丁和[桌面 LVGL 选项](../sdk/lvgl-9.1.cmake)，校验源码包、lv_conf.h、整组头文件和导出符号。编译并行度可用 `JOBS=2 bash tools/prepare-app.sh` 调低。脚本不联网，不改动原始 SDK。

输出在 `build/app-sdk/`。其中的 libglasslv.so 只给主机交叉链接使用，**不要覆盖设备运行库**。以后新开终端，设置 G2_HOST 和 G2_APP_SDK 即可继续开发，详见[应用接口](../sdk/README.md)。若使用默认工具链路径，且没有路线 B 的 build/libglasslv.so，工具也会自动找到 build/app-sdk。两套同时存在时请显式选择。

## 路线 B · 完整系统

用新终端，重新设置上面的 U、DL、top、bsp。不要加载独立工具链的 environment-setup。若 shell 启动文件会自动设置 CC、CXX、CROSS_COMPILE、PATH 或 PKG_CONFIG_SYSROOT_DIR，应先关闭相应设置再新开终端。厂商 SDK 为 U-Boot 和内核自带 Arm GNU 10.3，Buildroot 用户空间另有自己的编译器。

```bash
mkdir -p "$HOME/sdk/full"
tar -xzf "$bsp" -C "$HOME/sdk/full"
export G2_SDK="$HOME/sdk/full/$top"
cd "$G2_SDK"
./build.sh lunch
```

在菜单按文件名选 **rockchip_rk3506_g_evm_nand_defconfig**。厂商教程演示了 B 型 eMMC 的选择，菜单序号随版本变化。下面三层配置要对应同一目标。

| 层级 | 本项目参考值 |
| --- | --- |
| SDK | rockchip_rk3506_g_evm_nand_defconfig |
| 内核 | vanxoak_hd_rk3506g_evm_nand_defconfig |
| Buildroot | rockchip_hd_rk3506g_evm_nand_defconfig |

```bash
readlink -f output/defconfig
# 确认选型后执行一次完整编译
./build.sh
ls -l rockdev/
```

首次编译得到厂商基线。汐境 OS 的桌面、运行库和系统服务仍需按[构建指南](BUILD.md)集成。原厂板级配置与自行设计的硬件可能有差异，本仓库不提供定制板设备树和整机镜像。

### 复用编译结果

在仓库根目录设置 U，在 G2_SDK 指向已编译的完整 SDK 后执行下列检查。

```bash
unset G2_HOST G2_APP_SDK
cd "$G2_SDK"
readlink -f buildroot/output/latest
test -f buildroot/output/latest/staging/usr/include/lvgl/lv_conf.h
bash "$U/tools/prepare-sdk.sh"
cd "$U"
python3 glass.py build example/counter
```

latest 应指向 rockchip_hd_rk3506g_evm_nand。后续只编应用使用 glass.py，修改桌面时参考[局部编译说明](BUILD.md)，云游戏还有[独立串流进程](CLOUD.md)。需要排查时先看 SDK 内 output/sessions 的首条具体错误。若缺少 lv_conf.h 或校验不符，核对选型、补丁和 Buildroot 配置，避免混用两套 LVGL 文件。
