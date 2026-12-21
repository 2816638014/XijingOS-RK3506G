# 用 AI 开发汐境 OS 应用

目标是一个可安装的 `.gapp`。下载 [GitHub 仓库](https://github.com/2816638014/XijingOS-RK3506G) 后就有项目模板、系统头文件、LVGL 9.1、链接接口和打包工具。使用标准 Ubuntu 工具，不需要厂商包、账号、开发板或 Git LFS。安装到设备时才用到 ADB。

## 1. 在 Ubuntu 22.04 准备一次

Windows 可用 WSL 2 的 Ubuntu-22.04。以下命令都在 Ubuntu 终端执行。解压 GitHub 的 Code → Download ZIP，或用 Git 克隆。建议放在 Linux 主目录。已有项目副本可直接进入该目录。

```bash
sudo apt update
sudo apt install -y git python3 cmake patch tar gzip coreutils findutils util-linux \
  gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf binutils-arm-linux-gnueabihf libc6-dev-armhf-cross
# 已经下载或解压项目时跳过以下两行
git clone --depth 1 https://github.com/2816638014/XijingOS-RK3506G.git
cd XijingOS-RK3506G
```

通用编译器来自 Ubuntu 软件源。安装好以上工具后，创建、编译和检查普通应用全程可离线完成。

## 2. 先把示例跑通

```bash
unset G2_SDK G2_HOST G2_APP_SDK
python3 glass.py build example/counter
python3 glass.py check example/counter/build/local.demo.counter-1.2.0.gapp
```

第一次 build 自动在本地准备接口。看到 `Built` 和 `local.demo.counter` 的版本信息表示打包和离线校验成功。以后只重新编译选定应用。

## 3. 创建自己的项目

```bash
python3 glass.py new org.example.notes 我的笔记
python3 glass.py build apps/org.example.notes
python3 glass.py check apps/org.example.notes/build/org.example.notes-1.0.0.gapp
```

new 生成一个可运行的计数器模板。换成自己的 ID 和名字，创建后打开 [应用接口](../sdk/README.md)，在应用目录内改 `main.c`、`app.json` 和 `icon.png`。改用 C++17 时将 main.c 更名为 main.cpp，保留一个入口。资源放在 assets 目录。更新版本后按 build 输出的实际文件名校验。

### 可以直接交给 AI 的任务示例

打开仓库根目录作为 AI 的工作区。以下示例假定已经执行上一节的 new。修改「需求」一行即可换成自己的应用。

> 请在已有的 apps/org.example.notes 里实现汐境 OS 原生应用。先读 sdk/glass.h、sdk/README.md、example/counter/main.c 和 apps/lamp/main.c。目标是 RK3506G2、LVGL 9.1、ABI 1，使用 host 提供的 480 × 680 内容区和字体，适配单指操作。
>
> 需求是本地笔记，支持列表、新建、编辑、删除确认和重启后恢复。通过 host 的异步输入框编辑，处理取消和存储不可用的情况。日常文件放 data，临时内容放 cache，登录凭据只用 account。不要把密钥放进代码或资源。
>
> 只修改应用目录。沿用桌面已有的 LVGL 事件循环，后台线程不直接操作控件，卸载前释放计时器和工作线程。保持应用 ID 不变。
>
> 完成后执行 python3 glass.py build apps/org.example.notes，再用 python3 glass.py check 检查实际输出包。给出包路径、测试结果和仍需实机验证的交互。先不安装或覆盖设备上的应用。

## 4. 按需要参考现有应用

| 示例 | 构建命令 | 可参考的功能 |
| --- | --- | --- |
| [灯光](../apps/lamp/main.c) | `python3 glass.py build apps/lamp` | 检查接口大小和硬件可用性 |
| [墨汀](../apps/reader/main.cpp) | `python3 glass.py build apps/reader` | 文件、翻页、编码和阅读进度 |
| [哔哩轻看](../apps/bili/main.cpp) | `python3 glass.py build apps/bili` | HTTPS、封面和异步刷新 |
| [澪音](../apps/mira/README.md) | `python3 glass.py build apps/mira` | 麦克风、音频、图像与交互 |

两个云游戏客户端另带独立串流进程。已有对应版本、可信的 ARM worker 时，放到各自的 `assets/worker` 后也可单独改界面并打包。缺少进程时工具会中止，避免生成无法串流的安装包。进程本身的构建见[云游戏说明](CLOUD.md)。

## 5. 可选安装

仅对运行汐境 OS 的目标操作，先从多任务关闭同 ID 应用。确认包来自可信来源。Windows 用户也可以在能连接板子的 PowerShell 中运行 `python glass.py install 包路径`。同一 ID 的已有程序会被替换。

```bash
adb devices
python3 glass.py install apps/org.example.notes/build/org.example.notes-1.0.0.gapp
python3 glass.py list
```

安装后从桌面点图标启动。若有多台设备，先设置 ANDROID_SERIAL。编译、静态链接和包校验无法检验触摸响应、实际音质或第三方服务的可用性。

## 排错

- 找不到 arm-linux-gnueabihf-g++ 时安装第 1 节的 g++ 交叉包。目标是 32 位 ARM 硬浮点。
- 显示 GLIBCXX 或 GLIBC 版本过高时，请切到 Ubuntu 22.04 的发行版交叉工具。不要关闭版本检查。
- 提示缺少本地依赖时，确认是完整仓库。若此前配置了系统工程变量，执行第 2 节的 unset。可手动运行 `bash tools/prepare-app.sh` 重新校验和生成。
- 本地 `build/portable/` 中的 .so 只用于链接，函数没有运行实现。**只安装 .gapp，禁止将这些 .so 复制到板上**。设备使用系统自带的运行库。
- 构建应用失败时，先定位第一条编译或链接错误。配套库和版本说明见[依赖说明](../vendor/app/README.md)。
