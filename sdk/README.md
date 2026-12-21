# GlassDesk 应用开发接口 v1

在项目根目录使用 Windows Python 3 和 adb。请先按[工具链指南](../docs/VENDOR.md)准备 WSL Ubuntu-22.04 和配套 LVGL，编译目标为 ARMv7 Cortex-A7、hard-float、LVGL 9.1。普通应用无需重编 Linux、桌面或 FFmpeg。

```powershell
python glass.py new org.example.meter 计数测试
python glass.py run apps/org.example.meter
python glass.py list
```

new 复制可运行的计数器模板，拒绝覆盖已有目录。run 执行独立编译、生成 .gapp 并通过 ADB 安装，最后在桌面左滑、点图标启动。多台设备时设置 $env:ANDROID_SERIAL。更新请先在多任务关闭该程序；若设备端找不到桌面运行库，请先使用 GlassDesk 系统。不要把新应用放进 src 目录，那里是桌面本身的源码。

## 项目目录

- app.json 使用 UTF-8。id 是固定的反向域名，至少两段，每段以小写字母开头，可含数字、下划线和短横线。name 最多 16 个可打印字符，建议 2～5 个汉字。version 为三段数字，abi 固定为 1。
- icon.png 为 80 × 80 像素，推荐带圆角的透明 PNG。
- 顶层 *.c 或 *.cpp 会一起编译。混编时工具选用 g++，C++ 导出入口须保持 C 链接。示例从 glass.h 得到接口声明。额外库可按工具链情况扩充 tools/build-app.sh。
- assets/ 可选。资源文件名限英文字母、数字、点、横线、下划线，不要使用隐藏文件。打包载荷最多 200 个文件、10 MiB，实际还受 /userdata 剩余空间约束。
- build/ 自动生成 app.so 与 id-version.gapp。安装时校验路径、清单、ARM32 浮点 ABI、入口、图标尺寸、文件 SHA-256 与实机回读哈希。先写入隐藏临时目录，完成后通过 renameat2 切换。开发者本地安装允许同 id 覆盖与降级。商店按三段数字比较，只向已安装应用提供更高版本。

```json
{"id":"org.example.meter","name":"计数测试","version":"1.0.0","abi":1}
```

## 最小程序

```c
#include "glass.h"
#include <stddef.h>

int glass_app_v1(const glass_host *host)
{
    if (host->abi != GLASS_ABI || host->size < offsetof(glass_host, font) + sizeof(host->font)) return -1;
    lv_obj_t *label = lv_label_create(host->root);
    lv_obj_set_style_text_font(label, host->font(28), 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_label_set_text(label, "你好，RK3506G2");
    lv_obj_center(label);
    return 0;
}
```

[示例计数器](../example/counter/main.c) 演示按钮事件、改标题和退出。[glass.h](glass.h) 为准。

| 字段 | 用法 |
| --- | --- |
| root | 480 × 680 透明内容区，坐标从局部 (0,0) 开始。状态栏、导航、音量条和手势由宿主管理。避免把关键手势绑定到屏幕边缘 |
| font(px) | 中文用正像素值，负数选 Inter 西文字体。字体由宿主缓存，勿释放 |
| input(initial, secure, done) | 异步打开全键盘。secure 为 1 默认遮挡，完成回调收到 UTF-8，取消收到 NULL。需要保存文本时在回调返回前复制 |
| assets | 当前安装目录下的 assets，按只读使用 |
| data | 日常设置、阅读进度放 /mnt/sdcard/GlassData/id。无可写卡时兼容 /oem/cache/id，该目录按日常数据管理 |
| cache | 可重建内容用 /mnt/sdcard/GlassCache/id，无卡回退 /oem/GlassCache/id。机内 /oem 空间由所有应用共享 |
| account | 新增于 ABI 1 尾部。账号和授权用 /userdata/.glass-accounts/id。创建文件用 0600。不要放到 TF 卡或应用本体 |
| exit_app() | 请求显式退出并回到桌面。点底部横条或侧滑只把当前应用隐藏。重要状态请及时保存 |

可选指针先检查结构大小，如 `host->size >= offsetof(glass_host, account) + sizeof(host->account)`，再检查指针和路径。目录不可用时可能为 /dev/null，应提示无法持久化。数据目录在应用加载时确定，换卡后关闭再打开。清缓存只触及 cache。卸载前可分别指定保留项，SDK 不会替第三方应用纠正存错目录的数据。

主线程由宿主运行 LVGL 事件循环。入口创建控件后及时返回，成功返回 0。不要重复初始化 LVGL、设置 DRM、直接接管输入设备或在回调里阻塞。后台线程通过队列把结果交给 LVGL 线程。隐藏时计时器仍可能执行，避免无意义的动画和高频轮询。支持生命周期接口的应用可独立退出，旧应用可能需要重建宿主。没有持久后台服务保证。

## 分发与卸载

```powershell
python glass.py build apps/org.example.meter
python glass.py check apps/org.example.meter/build/org.example.meter-1.0.0.gapp
python glass.py install apps/org.example.meter/build/org.example.meter-1.0.0.gapp
python glass.py remove org.example.meter
```

安装位置为 /userdata/GlassApps/id。桌面卸载默认清缓存，日常数据和账号默认保留，可单独勾选。命令行 remove 保留三类数据。安装包是包含 app.json、icon.png、app.so、可选 assets 及 sha256.json 的 ZIP。当前是原生受信任插件，和桌面共享 root 权限。本地包自身的哈希只检查完整性。商店另用 Ed25519 验证发布目录，再核对包摘要。插件没有权限沙箱，只安装可信软件。参见[上架说明](../store/README.md)。

## MTP 安装与混合编译

可将 build 生成的 .gapp 放入 Windows 中 TF Card 的 Apps 目录（/mnt/sdcard/Apps），打开板端「文件」，点包名确认安装。安装流程与 PC 共用 tools/gapp.py，检查包大小、路径、ARM ABI、图标尺寸和摘要。安装目录和安装包收件箱相互独立。更新时先从多任务关闭旧版本。

应用根目录和 lib 子目录均可放 .c、.cpp 源文件，混用时采用 C++ 链接。示例见 apps/reader 与 apps/bili。主机接口末尾增加可选 play_https，使用前检查 host->size 和非空指针，只接受支持的 B 站 CDN HTTPS 流。原 ABI 1 插件仍兼容。UI 线程调用 LVGL，网络工作放在后台，使用计时器回到主线程。应用数据目录有可能位于共享 TF 卡，不要用该目录放账号信息。

## 连续滚动

C++ 应用可包含 glass_scroll.hpp 并在主线程维护一个 GlassScroll 对象。用 init(parent, y, height, rowHeight, rowCount, startPixel) 创建视口，设置 build 行绘制、hit 坐标点击和可选 drop 资源释放回调，调用 paint 后用约 18 ms 的 LVGL 定时器执行 tick。hit 坐标已包含列表滚动量。例子见 apps/bili/main.cpp 和 apps/reader/main.cpp。可选的 C 导出函数 glass_reopen_v1() 仅在从桌面再次打开已驻留应用时调用，首次加载仍走 glass_app_v1。应用从多任务或播放器返回时无需重建列表。

## 应用内返回与播放器扩展

ABI 仍为 1。应用可导出 `extern "C" int glass_back_v1(void)`，C 源文件省略 extern "C"。顶栏返回或任一侧滑时，桌面在 LVGL 主线程调用该函数。关闭当前子页并返回 1 表示已处理，返回 0 或不提供此函数让宿主回桌面。请先保存阅读位置、列表偏移等状态。播放器和输入法在宿主中先退回应用。底边上滑松手回桌面，滑动后停留约 360 ms 进入多任务，应用不拦截系统手势。屏幕底部 72 像素和左右各 36 像素建议留给手势。

新增可选的 host->play_bili(url, title, cid)，传入支持的 B 站 HTTPS 流、UTF-8 标题和十进制视频分段 cid。由宿主管理播放、倍速与按需获取公开弹幕。接口返回 0 代表接收请求，实际解码异步进行。旧版宿主可回退到 play_https。检查每个字段的末尾偏移，避免直接读取旧结构之外的内存。

```cpp
#include <cstddef>
#include "glass.h"
int open_video(const glass_host *h, const char *url, const char *title, const char *cid) {
    if (h->size >= offsetof(glass_host, play_bili) + sizeof(h->play_bili) && h->play_bili)
        return h->play_bili(url, title, cid);
    if (h->size >= offsetof(glass_host, play_https) + sizeof(h->play_https) && h->play_https)
        return h->play_https(url, title);
    return -1;
}
```

应用示例见 [哔哩轻看](../apps/bili/main.cpp) 和 [阅读](../apps/reader/main.cpp)。

## 应用驻留和音频播放

新版 `python glass.py new` 默认生成支持保留界面、可独立退出的应用。应用在 app.json 用布尔值明确声明能力，例子采用哔哩轻看的策略。

```json
{
  "id": "org.example.player",
  "name": "音乐台",
  "version": "1.0.0",
  "abi": 1,
  "background": {
    "keep_alive": true,
    "run": false,
    "playback": true,
    "screen_off": true
  }
}
```

| 字段 | 语义 |
| --- | --- |
| keep_alive | 允许保留应用根控件和内存状态。其余能力为 true 时必须开启。 |
| run | 亮屏时离开前台仍接收 GLASS_BACKGROUND，可继续必要任务。为 false 时进入 GLASS_RETAINED，应暂停计时器和绘制。 |
| playback | 通过宿主播放接口打开媒体后，上滑回桌面或进多任务可续听。侧滑返回列表停止播放。 |
| screen_off | 息屏时进入 GLASS_SCREEN_OFF，允许必要任务或宿主音轨继续运行。为 false 时收到 GLASS_SUSPENDED，宿主暂停该应用的播放，亮屏后恢复。 |

实现两个 C 导出函数。C++ 项目包含新版 glass.h，使用 C 链接。初始化时先建立资源，随后宿主按状态变化通知。此例中的 pulse 为应用自行创建的 LVGL 定时器。

```c
void glass_state_v1(int state) {
    if (state == GLASS_FOREGROUND) lv_timer_resume(pulse);
    else lv_timer_pause(pulse);
}
int glass_release_v1(void) {
    lv_timer_delete(pulse);
    return 1;
}
```

- `glass_release_v1` 运行在主线程。先停止提交网络或异步工作，未完成时返回 0，宿主稍后重试。所有线程已退出并 join，待执行回调、计时器和全局监听已注销，才能返回 1。宿主随后删除应用根对象并卸载动态库。对象删除事件仍须能安全执行。示例见阅读和哔哩轻看。
- 弹窗、系统键盘和宿主播放器会遮住应用。不要在后台发起输入、退出或抢占播放。应用自行控制工作线程和 LVGL 定时器。保留状态及后台策略是协作约定，原生插件没有进程隔离。只安装可信程序。
- 外部应用动态分配，无固定数量上限。声明保留界面的应用只在内存紧张或主动关闭时卸载。可用内存不足约 20 MiB 时优先放掉画面缓存，低于约 14 MiB 时宿主按最久未使用顺序回收闲置应用，跳过前台和音频所有者。无法释放到足够内存时拒绝新启动。keep_alive 关闭的协作应用仍可主动退出。使用时从 host 直接读取回调，后台输入、退出及播放入口会停用，不应缓存单个函数指针。不要把重要数据仅放内存中。
- 旧版缺少释放函数的插件以兼容模式运行。强制卸载活跃回调不安全，手动关闭此类插件会重建桌面，更新请先保存其他任务。编译 C++ 插件使用工具内置的 -fno-gnu-unique，确保动态库可卸载。

## 全屏游戏与多点触控

更新后的 ABI 1 宿主按名称查找两个可选函数。普通应用无需实现。C++ 插件需按 glass.h 使用 C 链接。参考 apps/cloud/main.cpp。

- `int glass_game_v1(void)` 返回 0 使用系统手势，返回 1 保留 LVGL 控件并关闭系统手势，返回 2 使用独占多点触控。2 要同时实现下一项。该函数为高频查询，勿阻塞或修改界面。
- `void glass_contacts_v1(const glass_point *points, unsigned count)` 每次收到完整触摸快照，最多 5 点。坐标是校准过的竖屏绝对坐标，范围为 0～479、0～853。每个 id 只在该次接触存续期间有效。按 id 对比相邻帧判断抬起，count 为 0 时全部释放，指针可为空。不可跨回调保存指针。
- 模式 1 和 2 下短按 PWR 退出并回桌面。长按 1 秒保留系统电源菜单，音量键独立工作。应用退出、息屏、失焦时主动释放输入和网络资源。关闭后台任务前按 glass_release_v1 的约定等待线程或子进程退出。
- 实时网络应用需要覆盖短暂无流量的间隙时，可在前台串流期间对 `/run/glass-net-live` 持有独占 flock，结束时关闭 fd。宿主每约 400 毫秒检查一次，静默约 10 秒后自动恢复 Wi-Fi 省电。文件存在本身不代表活跃。

## 应用控制 WS2812B

在前台 UI 线程使用 ABI 1 尾部新增的 `rgb`，兼容旧宿主前先检查结构大小。完整应用示例见 [lamp](../apps/lamp/main.c)。

```c
#include <stddef.h>
#include "glass.h"
int set_indicator(const glass_host *h, uint32_t color) {
    if (!h || h->abi != 1 || h->size < offsetof(glass_host, rgb) + sizeof(h->rgb) || !h->rgb)
        return -1;
    return h->rgb(color);
}
```

颜色为 `0xRRGGBB`，传 0 关灯。返回 0 成功，−1 表示接口不可用、颜色无效或写入失败，−2 表示控制中心已禁止点亮。离开前台会熄灭，恢复后按需重新申请。不要缓存回调或在工作线程直接使用，原生插件与宿主同权限，开关仅约束 SDK 和系统命令。
