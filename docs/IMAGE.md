# 汐境 OS · RK3506G2 NAND 整机镜像

[下载 v1.0.0](https://github.com/2816638014/XijingOS-RK3506G/releases/tag/v1.0.0) 中的 `XijingOS-RK3506G2-NAND-v1.0.0-update.img` 和 `SHA256SUMS.txt`。只需应用时直接打开[应用商店](../store/README.md)。

**仅用于本项目的 RK3506G2 定制板**，采用 256 MiB NAND、128 KiB 擦除块、2 KiB 页、D300T9307V1 480 × 854 屏和本项目引脚配置。原厂评估板、其他引脚布局、不同闪存及 RK3566 均不适用。相同处理器型号不足以判断兼容。镜像包含 Loader、U-Boot、分区表、misc、boot、recovery、rootfs、oem 和空白 userdata。rootfs 为 128 MiB，userdata 从扇区 `0x63a00` 起使用剩余容量。

## 刷入前

1. 全量升级会重写引导和分区，**按板载数据将全部清空处理**。先备份账号、应用和文件，准备原厂恢复镜像、驱动和可用的 Loader 恢复方式。断电取出 TF 卡。
2. 在 Windows 运行 `Get-FileHash .\XijingOS-RK3506G2-NAND-v1.0.0-update.img -Algorithm SHA256`，与校验表比对。v1.0.0 应为 `b5a73fea48d59b18f48f72c42916719d69b007f0488b4aae67faa563669bb267`。
3. 用数据线连接目标板，按板卡教程进入 Loader。在 RKDevTool 的「升级固件」页选择完整的 `.img`，确认只连接了目标设备、供电稳定，再执行升级。不要把整机文件写到单独的 boot 分区。升级完成前不要断电。
4. 首次启动会初始化应用目录并安装墨汀和哔哩轻看。自行连接 Wi-Fi，确认时间正确，再打开商店。默认关闭 SSH，未预置 Wi-Fi 网络和用户账号。开发镜像保留 USB ADB 与串口调试权限，请只连接可信主机。

## 验证范围

镜像从 SDK 构建目录单独组装，未复制设备数据。已核对 RKFW 校验、十项打包内容、boot 和 recovery 中的 FIT 数据及 SHA-256、UBI 块和分区容量。发布版重建了内核以移除本机构建标识。**本次未刷机验证完整镜像启动和恢复流程**。不要在唯一一块无法恢复的设备上直接试刷。
