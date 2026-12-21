# 应用构建依赖

这里保存 RK3506G2 汐境 OS 应用构建的输入文件，约 60 MiB。应用使用方法见[快速入门](../../docs/APPS.md)。

| 路径 | 来源与用途 |
| --- | --- |
| buildroot/dl/lvgl | LVGL 9.1 上游源码快照。随包保留 [MIT 许可](licenses/lvgl.txt)和各组件声明 |
| buildroot/package/lvgl/lvgl/9.1 | 万象奥科 Linux 6.1 v1.2.0 IoT/EVM 参考包中的 23 份 LVGL 补丁，按编号应用，保留原始作者和说明 |
| buildroot/dl/libpng | libpng 1.6.42 源码，[许可](licenses/libpng.txt)。供已有独立 Buildroot 工具链的开发者选择重新编译图形库 |
| include | [curl 8.6.0](licenses/curl.txt)、[ALSA 1.2.11](licenses/alsa-lib.txt)、[libjpeg-turbo 2.1.5](licenses/LICENSE.md) 的目标头文件。保留各文件原始许可和 [IJG 声明](licenses/README.ijg) |
| [接口清单](../../sdk/abi) | 依据目标系统动态导出表整理。每行是带可选版本的符号名，随后为函数标记 F 或数据对象大小 |

普通应用首次构建从本地原包生成 LVGL 9.1 头文件，检查桌面的 lv_conf.h 和完整头文件集合，依据接口清单生成链接占位库，后续复用缓存。链接器检查符号并写入目标运行库名称，设备上的动态加载器使用真正的系统库。占位库不可执行、部署或当作设备模拟器使用。

若已有单独的 Buildroot 编译器并希望重新编译 LVGL，可在项目根目录设置 G2_HOST 后执行 `bash tools/prepare-lvgl.sh`，再设置 `export G2_APP_SDK="$PWD/build/app-sdk"`。此路径也只读取本仓库内的源包。返回默认模式时清除 G2_HOST、G2_SDK 和 G2_APP_SDK。

请保留第三方授权文件和原有声明。仓库内不包含开发者登录信息或整机运行库。
