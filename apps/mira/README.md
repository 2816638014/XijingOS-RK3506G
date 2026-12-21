# 澪音 · 桌宠与语音对话

角色数据在主机端预处理，设备端使用帧、局部动作和音量信息组合画面。仓库只提供程序和通用角色配置示例。请自行准备获授权的模型和 80 × 80 PNG 图标，确认素材许可允许对应使用方式。

1. 在支持 OpenGL 的主机准备 Python、Pillow、NumPy、pygame-ce、PyOpenGL 和 live2d-py。原开发环境使用 live2d-py 1.1.1。
2. 在仓库根目录执行 `python3 apps/mira/bake.py 模型.model3.json --output build/my-pet`。检查生成的 idle.bin、pet.bin 和 role.json，需要时使用 `--scale`、`--offset` 和 `--split` 调整构图。
3. 内置角色沿用代码中的文件名。将生成的 idle.bin 复制为 `apps/mira/assets/yachiyo.bin`，role.json 复制为 `apps/mira/assets/yachiyo.json`，pet.bin 放在同目录。另备 `apps/mira/icon.png`。角色名、提示词和主题色见 [role.example.json](role.example.json)。
4. 执行 `python3 glass.py build apps/mira`。包内解压内容总量受 SDK 的 10 MiB 限制。过大时减小素材体积。
5. 安装后在应用里配置识别、对话、合成服务。各服务的模型和可用接口由提供方决定。默认不含任何密钥。向云端发送语音和对话前请确认服务条款及隐私设置。

接口配置位于设备的账号目录，仅限本机使用。切勿提交角色资源、私人提示词、录音、对话记录和 API 凭据。
