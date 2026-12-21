# 开发环境与局部编译

应用开发直接看[离线应用工具和 AI 示例](APPS.md)。编译底层系统时，请先按[厂商资料补全指南](VENDOR.md)准备系统环境。

## 1. 准备 BSP

参考环境是 Ubuntu 22.04 或同版 WSL 2，Vanxoak RK3506 Linux 6.1 SDK v1.2.0 IoT EVM，Buildroot 目标 `rockchip_hd_rk3506g_evm_nand`。从[核心板厂商教程](https://vanxoak.yuque.com/wb353n/hd-rk3506-evm)获取匹配的 SDK 与板型配置。按厂商流程完成首次 Buildroot 编译，保留输出目录里的目标文件。建议将 BSP 放在 Linux 文件系统的无空格路径下。

以下命令在同一个 Bash 会话执行。先进入本仓库根目录，将示例 BSP 路径换成本地位置。

```bash
export U="$PWD"
export G2_SDK="$HOME/sdk/rk3506_linux6.1_sdk_v1.2.0_iot_evm"
export L="$(realpath "$G2_SDK/buildroot/output/latest")"
test -e "$L/staging/usr/include/lvgl/lv_conf.h"
"$L/host/bin/arm-linux-gcc" -dumpmachine
"$L/host/bin/arm-linux-gcc" -dumpfullversion
(cd "$G2_SDK" && bash "$U/tools/prepare-sdk.sh")
```

参考编译器为 `arm-buildroot-linux-gnueabihf` GCC 12.4.0，ARMv7-A、Cortex-A7、NEON、硬浮点。准备脚本从 Buildroot 的 LVGL 9.1 对象生成 `build/libglasslv.so`，复制对应头文件到 `build/include/lvgl`，排除 RKADK 显示后端。它会验证 `lv_conf.h` 的校验值。若失败，核实 SDK 配置，混用不同的 LVGL 结构体布局可能导致宿主崩溃。

如果重用本机的 Buildroot 工具链和运行库，请保留 G2_SDK，清除 G2_HOST、G2_APP_SDK。只开发应用时可在新终端直接使用仓库内的[应用依赖](../vendor/app/README.md)。

## 2. 编译和验证应用

```bash
cd "$U"
python3 glass.py build example/counter
python3 glass.py check example/counter/build/local.demo.counter-1.2.0.gapp
readelf -h example/counter/build/app.so
python3 glass.py build apps/lamp
```

检查 ELF32、ARM、DYN 和 hard-float。安装工具需要 ADB，连接多台设备时通过 `ANDROID_SERIAL` 明确选择。Windows 也可以在仓库根目录运行 `python glass.py build example/counter`。默认调用 Ubuntu-22.04 的 WSL 默认用户，可通过 `G2_WSL` 指定发行版。非默认工具链位置建议直接在 WSL 设置变量并运行。

## 3. 编译桌面和多媒体

准备系统编译工具、Python 3、pkg-config、Meson、Ninja、CMake、OpenSSL 和厂商 SDK 的预编译工具。Buildroot 需有 DRM、ALSA、FreeType、libpng、TurboJPEG、curl、OpenSSL、wpa_client、RGA 开发库。FFmpeg 脚本读取厂商 SDK 的 `buildroot/dl/ffmpeg/ffmpeg-4.4.4.tar.xz`。

```bash
cd "$U"
python3 tools/fetch-deps.py media
cd "$G2_SDK"
test -s output/g2-glass/dav-out/lib/libdav1d.a || bash "$U/tools/dav.sh"
test -s output/g2-glass/ff/lib/libavformat.a || bash "$U/tools/ffmpeg.sh"
bash "$U/tools/build.sh"
file "$U/build/glassdesk"
```

只改桌面时重跑最后的构建脚本即可。首次编译还需准备运行资源。以下命令需 Python 的 Pillow、NumPy 和 pypinyin 0.55.0，推荐在虚拟环境安装。CA 文件请使用可公开分发的系统根证书包，不要使用含企业或自签根证书的个人信任库。

```bash
cd "$U"
python3 -m pip install Pillow numpy pypinyin==0.55.0
python3 tools/fetch-deps.py words
python3 tools/texture.py
python3 tools/pinyin.py
python3 tools/phrases.py
python3 tools/reader-assets.py
python3 glass.py build apps/reader
python3 glass.py build apps/bili
```

将可信的公共 CA 证书合集放在 `assets/web-ca.pem`。词库、纹理和 GBK 码表由脚本在本地生成。运行测试用 `bash tools/test-host.sh`。

## 4. 系统集成

先看[系统约定](SYSTEM.md)。在可恢复的 BSP 副本中操作。外置模块要求目标内核已完成编译，具备匹配的 `.config`、`Module.symvers` 和时钟驱动。M0、CPU 频率及电源管理必须与具体板型匹配。

```bash
cd "$U"
python3 tools/fetch-deps.py usb
cd "$G2_SDK"
bash "$U/tools/umtp.sh"
bash "$U/tools/build-cpu.sh"
bash "$U/tools/build-m0.sh"
```

按[商店说明](../store/README.md)准备公钥和源，确认厂商覆盖层含目标 Wi-Fi 模块 `8821cu.ko`。审阅 `tools/sdk-overlay.sh` 和 `system/rk3506g2-post.sh` 后，再在 SDK 根目录执行 `bash "$U/tools/sdk-overlay.sh"`。此操作会写入厂商板级目录。确认 Buildroot 已注册对应的 post-build 脚本和 overlay。后处理会裁剪目标目录的演示程序、pip 和打包工具。

| 改动 | 厂商 SDK 根目录中的命令 |
| --- | --- |
| 单个已启用的包 | `./build.sh bmake:包名-rebuild` |
| Linux 内建驱动或内核选项 | `./build.sh kernel` |
| 根文件系统 | `./build.sh rootfs` |
| 已就绪的分区镜像 | `./build.sh firmware` |

编译不等于刷机。此处不提供 NAND 擦写脚本。保留自己板型的设备树、分区表、引导程序、恢复方案和用户数据。
