# 底层系统开发 · 准备万象奥科 SDK

写应用请直接使用[应用开发指南](APPS.md)。本页供需要编译桌面、运行库、内核或系统原生组件的开发者使用。

目标为 RK3506G2、HD-RK3506-EVM、NAND，用户空间为 ARM32 hard-float。本文按万象奥科的[资料下载](https://vanxoak.yuque.com/wb353n/hd-rk3506-evm/rkyv9axouy325rbk)、[交叉编译环境搭建](https://vanxoak.yuque.com/wb353n/hd-rk3506-evm/aln4ux6hkgxqds97)和[SDK 编译](https://vanxoak.yuque.com/wb353n/hd-rk3506-evm/or02zhrg3shiycuf)整理。

## 找对文件

打开厂商「资料下载」，按核心板型号、存储类型和底板选择 Linux 6.1 v1.2.0 IoT/EVM 资料。检查文件名里的日期和版本。下面是本项目使用过的文件及本地计算的 SHA-256，厂商更新后可能变化。只用官方渠道取得的可信文件。哈希仅用于核对版本和完整性。

在 Ubuntu 22.04 x86_64 或 WSL2 的 Ubuntu 22.04 中操作。下载目录可在 Windows 分区，工具链和 BSP 解压到 Linux 文件系统的英文无空格目录。解压和编译都用普通用户。先按厂商文档准备主机依赖，主机工具包括 Bash、Python 3、GNU tar、xz-utils、patch、CMake 3.13+、Make、GCC、binutils 和 coreutils。

使用系统包管理器准备好依赖后，进入已克隆的汐境 OS 仓库根目录。将 `DL` 改为实际下载目录。路径与哈希对应本次参考版本。

```bash
export U="$PWD"
DL="$HOME/Downloads"
top=rk3506_linux6.1_sdk_v1.2.0_iot_evm
bsp="$DL/${top}_20261127_MD5_2c8fff6cfde01edb973487b1b8c76273.tar.gz"
echo "3d60018097db31731c3e73a9dbdb162dcc9266f6daccb8e9de7d968e65834bd8  $bsp" | sha256sum -c -
```

遇到 FAILED 先停止，检查下载是否完整及版本是否相同。厂商例文中的压缩包名和解压目录可能更早。可用 `tar -tzf "$bsp" | head` 检查顶层目录。

## 完整系统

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

首次编译得到厂商基线。汐境 OS 的桌面、运行库和系统服务仍需按[构建指南](BUILD.md)集成。原厂板级配置与自行设计的硬件可能有差异，源码树不提供定制板设备树源文件。[发布镜像](IMAGE.md)只适用于本项目定制板，不能直接刷入原厂评估板。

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
