# 汐境 OS · RK3506G

为 RK3506G2 编写的嵌入式 Linux 桌面和应用开发套件。桌面使用 LVGL 9.1，通过 DRM/KMS 输出到 480 × 854 竖屏。应用以 C 或 C++ 编写，编译成 ARM32 插件后打包成 `.gapp`。

[补齐厂商 SDK 与工具链](docs/VENDOR.md) · [局部编译](docs/BUILD.md) · [应用 SDK](sdk/README.md) · [系统接口](docs/SYSTEM.md) · [云游戏](docs/CLOUD.md) · [应用商店](store/README.md)

## 从哪里开始

| 目标 | 先看这里 |
| --- | --- |
| 编写第一个应用 | [计数器](example/counter/main.c) 演示按钮、异步输入和退出。[灯光](apps/lamp/main.c) 演示可选系统接口 |
| 修改桌面 | [场景与手势](src/scene.cpp)、[显示与输入](src/driver.cpp)、[插件生命周期](src/runtime.inc) |
| 编译 Linux 用户空间 | [交叉编译与局部构建](docs/BUILD.md)、[启动脚本](system/S11glassdesk)、[系统覆盖层](tools/sdk-overlay.sh) |
| 分析功耗 | [采样和调度](src/energy.inc)、[息屏联网](src/standby.inc)、[CSV 分析](tools/analyze-power.py) |
| 管理应用 | [包校验](tools/gapp.py)、[设备安装器](system/glass-install)、[签名目录](store/publish.py) |

只做应用开发时，可以从厂商 SDK 提取三项依赖，用独立工具链生成 LVGL 9.1 接口文件，省去整机编译。请先完成[应用开发环境准备](docs/VENDOR.md)，然后在仓库根目录执行下列命令。

```bash
python3 glass.py new org.example.notes 我的笔记
python3 glass.py build apps/org.example.notes
python3 glass.py check apps/org.example.notes/build/org.example.notes-1.0.0.gapp
```

安装前从设备多任务关闭同名应用。仅在已运行汐境 OS 的目标上执行 `python3 glass.py install 包路径`。未连接设备也能创建、编译和检查。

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

本仓库提供 Linux 软件源码、工具链准备脚本、构建工具、接口说明和测试。厂商 BSP、完整编译器发行包、板级设备树和可刷写镜像均需另外准备。无 PCB、网表、原理图、账号、密钥、私人媒体或设备备份。不要直接用这些板级服务替换另一块开发板的系统。

运行 `bash tools/test-host.sh` 可在 Linux 主机测试息屏 Wi-Fi、充电事件和电量采样。测试使用模拟状态与合成数据，不访问设备。

原生应用与桌面共享进程和权限，仅安装可信来源的代码。第三方组件及其许可见 [NOTICE.md](NOTICE.md)。
