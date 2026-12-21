# 来源、许可与发布边界

仓库为汐境 OS 的 Linux 软件开发资料。未为全部代码统一指定新的授权协议。各文件原有声明继续适用，使用和再分发前请核对相应条款。

| 内容 | 许可或来源 |
| --- | --- |
| Linux 驱动 | 参见源码 SPDX 标记和 [GPL-2.0](kernel/GPL-2.0)。保留上游作者署名 |
| 字体 | [中文](assets/OFL.txt)、[Inter](assets/Inter-OFL.txt)、[表情](assets/emoji-OFL.txt)、[符号](assets/symbols-OFL.txt)、[日文](assets/jp-OFL.txt) |
| 拼音与词表 | [pypinyin](assets/pypinyin-LICENSE.txt)、[jieba](assets/jieba-LICENSE.txt) |
| 音频与压缩 | [Sonic](vendor/sonic/COPYING)、[miniz](apps/reader/lib/LICENSE.miniz)、[TinyXML2](apps/reader/lib/LICENSE.tinyxml) |
| JSON 与二维码 | [cJSON](apps/bili/lib/LICENSE.cJSON)、[Nayuki 二维码库](apps/cloud/lib/qrcodegen.c) |
| 云游戏 | [原生客户端上游](https://github.com/Steve1451-dot/yuanshi-ys-ns)、[客户端和依赖的许可声明](apps/cloud/assets/LICENSE.txt) |

[澪音](apps/mira/README.md)内置《超时空辉夜姬！》月见八千代的设备端转换素材和图标，模型来源为「雪熊企划 · 八千代辉夜姬」。原始模型、工程和纹理不随仓库分发。角色与模型权利归各自权利人，代码许可不涵盖上述素材。另行使用或再分发前请核实相应授权。

仓库内含 LVGL 9.1 和 libpng 的源包、配套补丁及应用开发头文件，见[第三方依赖与许可](vendor/app/README.md)。Rockchip BSP、完整工具链、FFmpeg、dav1d、Opus、uMTP 和云游戏上游压缩包不随仓库分发。系统构建所需来源和校验见[底层系统指南](docs/VENDOR.md)和[依赖脚本](tools/fetch-deps.py)。发布包含第三方组件的固件或程序时，请另行履行对应许可义务。

第三方服务名称用于说明适配对象，客户端与相应服务商没有官方隶属关系。请遵守平台规则和内容授权。
