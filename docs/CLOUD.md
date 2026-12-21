# 两个云游戏实验客户端

这两个非官方客户端在 RK3506G2 上接收远端串流，本地 ARM CPU 执行视频软解，RGA 参与画面转换，音频由 Opus 和 ALSA 处理。它们不含游戏本体。使用前请确认服务条款，优先使用测试账号。账号验证、服务版本、网络丢包都可能影响使用。

| 应用 | 当前状态 |
| --- | --- |
| [云原神 0.1.10](../apps/cloud/main.cpp) | 此前可扫码、恢复登录、排队并进入游戏，建议 360p。仅有单指输入时无法同时按住摇杆与转动视角 |
| [云星铁 0.1.2](../apps/starrail/main.cpp) | **无法进入游戏**。扫码和串流可到达云端画面，游戏内报登录异常 `1001_2`。尚未确认根因，不建议反复付费重试 |

## 单独修改界面

如果已有从可信编译环境生成的对应版本 ARM 串流进程，将其放在 `apps/cloud/assets/worker` 或 `apps/starrail/assets/worker`。在仓库根目录运行 `python3 glass.py build apps/cloud` 或 `python3 glass.py build apps/starrail` 即可更新界面并重新打包。两个进程不能混用。普通应用开发见[快速入门](APPS.md)。

## 重编底层串流进程

先依照[构建指南](BUILD.md)准备 LVGL、FFmpeg 和 dav1d。需要 CMake、GNU patch、Python 3、pkg-config、Make 和目标 SDK 的 C++20 编译器。请保留补丁原有换行。仓库里的 `.gitattributes` 已指定该文件不做文本转换。

```bash
cd "$U"
python3 tools/fetch-deps.py cloud
cd "$G2_SDK"
bash "$U/tools/build-cloud.sh"
bash "$U/tools/build-starrail.sh"
cd "$U"
python3 glass.py check apps/cloud/build/glass.cloud-0.1.10.gapp
python3 glass.py check apps/starrail/build/glass.starrail-0.1.2.gapp
```

脚本校验[上游固定提交](https://github.com/Steve1451-dot/yuanshi-ys-ns/tree/057cdf45f677c29ffd4a5a84535f0ccd97218275)和 Opus 1.4，应用 [Linux 补丁](../apps/cloud/port/linux.patch)，在 BSP 的 `output/g2-glass` 下构建传输库。云星铁共享底层对象，在隔离的工作目录应用自己的配置。最后生成每个应用的 `assets/worker` 并打包。只编译 LVGL 入口会漏掉独立进程。

## 使用和退出

使用官方手机应用扫描设备上显示的二维码，确认目标及账号。遇到额外安全验证时停止，改用官方客户端。手动确认队列后可能消耗时长或余额。短按电源键退出串流，正常退出会保留本机授权，需要解除时在应用里选择清除登录。

两个客户端分别保存本机授权和随机设备标识，具体位置见 [ipc.hpp](../apps/cloud/port/ipc.hpp)。它们独立于普通应用缓存。不要公开二维码、账号目录、会话文件、设备标识、调试日志或抓包。反馈问题只需客户端版本、错误码和不含个人信息的复现步骤。

本次发布检查只做交叉编译、打包和离线校验，没有测试线上服务可用性。
