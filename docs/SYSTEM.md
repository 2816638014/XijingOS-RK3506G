# 系统接口与运行边界

## 从开机到应用

`S11glassdesk` 调用工厂安装器、CPU 初始化和 `glass-watch`。监护脚本拉起 `/usr/bin/glassdesk`，桌面打开 DRM、输入和媒体服务，按需加载应用。插件通过 C ABI 在同一进程运行，界面使用宿主的 LVGL 堆和事件循环。

| 接口 | 实现与约定 |
| --- | --- |
| 显示 | [driver.cpp](../src/driver.cpp) 打开 `/dev/dri/card0`，使用 480 × 854 的 XRGB8888 帧缓冲。应用内容区为 480 × 680 |
| 输入 | 读取 Linux evdev 事件。触摸校准位于驱动适配层，设备键名包括 `recover-volume-up`、`loder-volume-down` 和 `g2-power-key` |
| 亮度 | [调光曲线](../src/dimming.hpp) 与 DRM 色表配合。最低可见亮度使用非零档，低档唤醒时先以 20 档启动，65 ms 后恢复 |
| 音频 | [ALSA 配置](../system/asound.conf) 提供 default 和 Master。录音走 hw:0,0。音量、路由和播放管理见 [media.cpp](../src/media.cpp) |
| 网络 | wlan0、wpa_supplicant、nl80211 和 [g2-wifi](../system/g2-wifi)。空闲息屏 30 秒后可临时断开，播放、录音或传输时保留。手动关闭会保留驱动并阻止自动回连 |
| 电源 | [g2-power](../system/g2-power.c) 独立执行低压保护。桌面读取 power_supply 下的 g2-storage，正电流表示充电。电量为电压估算 |
| 性能 | [energy.inc](../src/energy.inc) 管理三核、负载、温度和采样。M0 和调频模块位于 system 子目录，对时钟和内核版本有严格要求 |
| USB | [glass-usb](../system/usb/glass-usb) 管理 adb、dual、mtp、charge。当前 MTP 配置公开已挂载 TF 卡。开启 ADB 前请确认主机可信 |
| 插件 | [runtime.inc](../src/runtime.inc) 使用 dlopen 及 glass_app_v1。输入、音量和 RGB 应通过[宿主 API](../sdk/README.md)调用 |

## Wi-Fi 开关

用户通过桌面或设置手动关闭 Wi-Fi 时，`g2-wifi off` 断开连接并清空运行中的网络列表，保留已保存的网络。下次启动时，[网络启动脚本](../system/zz-g2-wifi) 在 `wpa-conf.sh` 之后读取关闭标记，防止自动连接。手动开启后，`g2-wifi on` 重新加载原配置。

息屏和低电量策略使用 `park` 和 `resume`，两者都尊重手动开关。应用不能仅凭 `wlan0` 是否存在判断联网状态。`g2-wifi status` 中的 `enabled` 表示用户开关，`wpa_state` 表示无线关联状态。

## 应用路径

| 用途 | 默认目录 | 卡不可用时 |
| --- | --- | --- |
| 安装本体 | `/userdata/GlassApps/<id>` | 同左 |
| 日常数据 | `/mnt/sdcard/GlassData/<id>` | `/oem/cache/<id>` |
| 可删除缓存 | `/mnt/sdcard/GlassCache/<id>` | `/oem/GlassCache/<id>` |
| 登录与授权 | `/userdata/.glass-accounts/<id>` | 同左 |

使用宿主传入的路径。返回 `/dev/null` 表示相应目录不可用。缓存和账号独立，清理动作由应用管理界面确认。云游戏另有独立目录。将应用关闭后再换卡，避免写入旧路径。

## Linux 集成

[内核源码片段](../kernel/drivers)按 Linux 6.1 目录组织。参考内核使用 `CONFIG_TOUCHSCREEN_DX_TOUCH=y` 和 `CONFIG_RK3506G2_CONTROLS=y`。触摸 Kbuild 条目为 `obj-$(CONFIG_TOUCHSCREEN_DX_TOUCH) += dx_touch.o`，另一个条目为 `obj-$(CONFIG_RK3506G2_CONTROLS) += g2-controls.o g2-ws2812b.o g2-cap.o`。需自行配置匹配的 Kconfig、设备树、输入设备及板级驱动。调频补丁在 [system/cpu](../system/cpu)，先检查当前内核是否已经包含对应改动。

这些驱动和脚本仅供相同 Linux 方案集成。仓库不提供板级连线或引脚文件。不要在未匹配电源、ADC、时钟、内存保留区和总线所有权的设备上加载 M0 或操作电源管理。

## 诊断

- `adb shell pidof glassdesk` 查看桌面进程。应用打不开时检查是否已经关闭旧版、插件是否为 ARM hard-float、运行库是否齐全。
- `adb shell cat /sys/class/backlight/backlight/brightness` 读取亮度档位，息屏还要核对 bl_power。档位本身无法证明面板实际发光。
- 从功耗页导出 CSV，在主机执行 `python3 tools/analyze-power.py 数据文件.csv --cores`。原始数据可能含应用使用记录，请留在本地。
- `/tmp/glass.log` 和 `/tmp/glass-previous.log` 只供本机排错。公开反馈前删除账号、连接地址、文件名及标识符。
