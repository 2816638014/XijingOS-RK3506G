# 汐境 OS · RK3506G

为 RK3506G2 编写的嵌入式 Linux 桌面和应用开发套件。桌面使用 LVGL 9.1，通过 DRM/KMS 输出到 480 × 854 竖屏。应用以 C 或 C++ 编写，编译成 ARM32 插件后打包成 `.gapp`。

[用 AI 开发应用](docs/APPS.md) · [应用接口](sdk/README.md) · [系统接口](docs/SYSTEM.md) · [云游戏](docs/CLOUD.md) · [应用商店](store/README.md)

## 下载与安装

[最新应用包](https://github.com/2816638014/XijingOS-RK3506G/releases/latest) · [RK3506G2 NAND 专用整机镜像](https://github.com/2816638014/XijingOS-RK3506G/releases/tag/v1.0.0) · [商店升级与离线安装](store/README.md)

打开「应用商店」即可从 GitHub Releases 获取签名目录，选中应用后才下载对应的 `.gapp`。只安装应用无需下载镜像或厂商 SDK。**整机镜像会重写 NAND 分区及用户数据**，只适用于本项目定制板，详见[镜像说明](docs/IMAGE.md)。

## 实机截图

| 桌面与电量小组件 | 澪音 · 八千代桌宠 | 功耗分析 |
| :---: | :---: | :---: |
| [![桌面上的电量、应用图标和亮度滑条](docs/screenshots/desktop.png)](docs/screenshots/desktop.png) | [![澪音的桌宠时钟与悬浮对话按钮](docs/screenshots/pet.png)](docs/screenshots/pet.png) | [![十分钟内的电池净功率、电量与运行应用数](docs/screenshots/monitor.png)](docs/screenshots/monitor.png) |

<details>
<summary>查看更多实机截图 · 应用管理、多任务与计算器</summary>

| 应用管理 | 多任务 | 计算器 |
| :---: | :---: | :---: |
| [![已安装应用的本体和缓存大小](docs/screenshots/manager.png)](docs/screenshots/manager.png) | [![多任务中的驻留应用和内存占用](docs/screenshots/multi.png)](docs/screenshots/multi.png) | [![计算器中输入的 3506](docs/screenshots/calculator.png)](docs/screenshots/calculator.png) |

</details>

截图直接采自 RK3506G2 的显示缓冲区。为隐藏网络名称，统一截取顶部状态栏以下的 480 × 800 区域。点击图片可查看原图。

## 先编译一个应用

仓库已包含约 60 MiB 应用依赖。只写应用，下载本仓库并安装 Ubuntu 通用工具即可。使用 Ubuntu 22.04 或对应 WSL 2，在项目根目录执行以下命令。

```bash
sudo apt update
sudo apt install -y python3 cmake patch tar gzip coreutils findutils util-linux gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf binutils-arm-linux-gnueabihf libc6-dev-armhf-cross
python3 glass.py build example/counter
python3 glass.py check example/counter/build/local.demo.counter-1.2.0.gapp
```

首次构建自动准备接口，之后可离线开发。参阅[从零创建应用和 AI 任务示例](docs/APPS.md)。安装前从多任务关闭同 ID 应用，只在已运行汐境 OS 的目标上执行 `python3 glass.py install 包路径`。

## 从哪里开始

| 目标 | 先看这里 |
| --- | --- |
| 编写第一个应用 | [计数器](example/counter/main.c) 演示按钮、异步输入和退出。[灯光](apps/lamp/main.c) 演示可选系统接口 |
| 修改桌面 | [场景与手势](src/scene.cpp)、[显示与输入](src/driver.cpp)、[插件生命周期](src/runtime.inc) |
| 编译 Linux 用户空间 | [交叉编译与局部构建](docs/BUILD.md)、[启动脚本](system/S11glassdesk)、[系统覆盖层](tools/sdk-overlay.sh) |
| 分析功耗 | [采样和调度](src/energy.inc)、[息屏联网](src/standby.inc)、[CSV 分析](tools/analyze-power.py) |
| 管理应用 | [包校验](tools/gapp.py)、[设备安装器](system/glass-install)、[签名目录](store/publish.py) |

## 应用与状态

| 名称 | 公开内容 | 已知边界 |
| --- | --- | --- |
| 流影、听澜、拾音、拾光 | [本地媒体](src/media.cpp) | FFmpeg 软件解码，RGA 辅助缩放、旋转和色彩转换。建议 360p 或 480p |
| 墨汀 | [TXT、EPUB 阅读器](apps/reader) | 支持 UTF-8、GBK 和无加密 EPUB，主要面向文字 |
| 哔哩轻看 | [非官方视频客户端](apps/bili) | 推荐、搜索、播放、弹幕。平台接口可能变化 |
| 澪音 | [语音对话、桌宠和素材转换工具](apps/mira/README.md) | 内置月见八千代的转换素材、触摸互动与角色配置。语音和对话接口需自行配置 |
| 云原神 · 实验 | [客户端与串流进程](apps/cloud) | 曾在本项目上进入游戏。单指操作，画面与声音表现受网络和软解性能影响 |
| 云星铁 · 实验 | [独立应用与共用串流适配](apps/starrail) | **无法进入游戏**。可到云端画面，但游戏内登录报 `1001_2`，原因未确认 |

## 发布范围

本仓库提供 Linux 软件源码、工具链准备脚本、构建工具、接口说明和测试。只有编译底层系统时才需按[系统环境指南](docs/VENDOR.md)另行准备厂商 SDK。源码树不含完整编译器发行包或板级设备树源文件。发布镜像含启动所需的编译后设备树。无 PCB、网表、原理图、个人账号、私钥、私人媒体或设备备份。不要直接用这些板级服务替换另一块开发板的系统。

运行 `bash tools/test-host.sh` 可在 Linux 主机测试息屏 Wi-Fi、充电事件和电量采样。测试使用模拟状态与合成数据，不访问设备。

原生应用与桌面共享进程和权限，仅安装可信来源的代码。第三方组件及其许可见 [NOTICE.md](NOTICE.md)。
