# 澪音 · 桌宠与语音对话

仓库包含雪熊企划「八千代辉夜姬」模型转换出的运行素材。内置角色为月见八千代。设备端使用预渲染的画面组合眨眼、口型和摸头动作。

## 直接编译内置角色

先按[厂商资料补全指南](../../docs/VENDOR.md)准备编译环境。在仓库根目录运行以下命令。直接编译不需要原始模型、OpenGL 或 Live2D 工具。

```bash
python3 glass.py build apps/mira
python3 glass.py check apps/mira/build/glass.mira-0.1.5.gapp
```

| 文件 | 用途 |
| --- | --- |
| `assets/yachiyo.bin` | 180 帧待机动作及逐帧的眼睛、嘴部图块 |
| `assets/pet.bin` | 25 帧触摸互动姿态 |
| [assets/yachiyo.json](assets/yachiyo.json) | 角色提示词、问候语、互动台词和界面配色 |
| [icon.png](icon.png) | 80 × 80 桌面图标 |

录音识别、聊天、语音合成的接口需在设备上自行配置。包内不含服务凭据。素材来源和使用范围见[版权说明](../../NOTICE.md)。

## 可选 · 转换自有模型

请在独立工作副本中操作并保留内置素材。仅使用有权处理的模型，确保参数名称和表情与转换脚本兼容。其他模型可能需要修改脚本中的参数映射。

1. 在支持 OpenGL 的主机准备 Python、Pillow、NumPy、pygame-ce、PyOpenGL 和 live2d-py。原开发环境使用 live2d-py 1.1.1。
2. 在仓库根目录执行 `python3 apps/mira/bake.py 模型.model3.json --output build/my-pet`。检查生成的 idle.bin、pet.bin 和 role.json，需要时使用 `--scale`、`--offset` 和 `--split` 调整构图。
3. 内置角色沿用代码中的文件名。将生成的 idle.bin 复制为 `apps/mira/assets/yachiyo.bin`，role.json 复制为 `apps/mira/assets/yachiyo.json`，pet.bin 放在同目录。如替换内置角色，请准备对应的 80 × 80 PNG 图标并替换 `apps/mira/icon.png`。角色名、提示词和主题色见 [role.example.json](role.example.json)。
4. 执行 `python3 glass.py build apps/mira`。包内解压内容总量受 SDK 的 10 MiB 限制。过大时减小素材体积。
5. 安装后在应用里配置识别、对话、合成服务。各服务的模型和可用接口由提供方决定。默认不含任何密钥。向云端发送语音和对话前请确认服务条款及隐私设置。

上述四个内置文件已由 Git 跟踪，修改角色提示词后请在提交前检查差异。接口配置位于设备的账号目录，仅限本机使用。切勿提交未经授权的角色资源、私人提示词、录音、对话记录和 API 凭据。
