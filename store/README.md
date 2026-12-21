# 应用商店与 GitHub Releases

打开「应用商店」自动读取[最新正式版目录](https://github.com/2816638014/XijingOS-RK3506G/releases/latest/download/catalog.v1)。显示 GitHub 表示目录已通过内置 Ed25519 公钥验证。点击安装或更新时，商店按签名目录中的标签、应用 ID 和版本下载一个包，核对长度、SHA-256、包内文件与元数据。不会自动刷机、下载镜像或覆盖同版本应用。更新前请从多任务关闭对应应用。

[手动下载](https://github.com/2816638014/XijingOS-RK3506G/releases/latest)后可把可信的 `.gapp` 放入 TF 卡的 `Apps` 目录，按设备提示安装。手动安装请先核对 `SHA256SUMS.txt`。云星铁仍因 `1001_2` 无法进入游戏。

## 已有设备与备用源

配套旧版商店可在仓库根目录运行 `python3 store/update-device.py`，需 Python 3、ADB 和已连接的开发板。脚本仅支持已知版本和相同的发布公钥，保留原有局域网地址、应用和账号。有自定义地址时，在软件源页点「恢复默认地址」切回 GitHub。新镜像已带此更新。重编系统时如需官方源，在干净的检出目录使用 `cp -n store/official.pub store/publisher.pub` 和 `cp -n store/official-sources.txt store/sources.txt`。已有自建签名配置请勿混用。

GitHub 不可达时，可把同一版本的 `catalog.v1` 和所需 `.gapp` 原名保存在电脑同一目录。无需镜像、SDK 或签名私钥。运行以下命令后重新打开商店。

```bash
adb reverse tcp:18706 tcp:18706
python3 store/server.py --folder /path/to/release
```

局域网镜像加 `--lan 主机私网地址/前缀长度`，在设备上修改软件源为该主机地址和端口 18706。镜像只提供当前目录引用的包。网络异常时检查设备时间、DNS、GitHub 和 release-assets.githubusercontent.com 的 HTTPS 访问。请勿关闭证书验证。

## 维护正式版

1. 编译 [release-apps.json](release-apps.json) 中全部应用。包内容有变化时递增应用版本。用已有发布私钥在仓库外签名。以下示例中的环境变量只保存文件路径。
2. 在 Linux 上执行以下检查，上传输出目录内的目录文件和全部应用包。新建与签名标签一致的 GitHub Release，将其设为 Latest。仅发布固件时请勿把缺少签名目录的版本设为 Latest。保留历史标签和包，供旧目录下载。
3. 每次发布核对附件列表与 SHA-256。商店只信任本仓库正式下载路径及其 HTTPS 资源跳转。旧版自建源仍支持以摘要命名的应用包。

```bash
python3 store/publish.py --release v1.0.1 --signing-key "$PUBLISHER_KEY"
python3 store/check-release.py build/release-v1.0.1
(cd build/release-v1.0.1 && sha256sum catalog.v1 *.gapp > SHA256SUMS.txt)
```

## 自建应用商店

从仓库根目录运行。先编译 [apps.json](apps.json) 中列出的应用。默认清单只发布墨汀和哔哩轻看，其他应用可以显式添加。准备 Python 3 和 OpenSSL 3。

```bash
cp store/sources.example.txt store/sources.txt
python3 store/publish.py --export
python3 store/server.py
```

首次发布生成本地 Ed25519 签名私钥和公钥。私钥只留在发布主机，安全离线备份。公钥和 `sources.txt` 由系统构建者部署到目标的 `/usr/lib/glass/`。已有设备若信任另一把公钥，会拒绝新签名。不要关闭验签。

默认只监听回环地址的 18706 端口。USB 调试连接可用 `adb reverse tcp:18706 tcp:18706`。局域网使用 `python3 store/server.py --lan 主机私网地址/前缀长度`，在设备选择同一网络中的服务器。互联网部署请使用 HTTPS 静态站点，只上传工具输出的 `build/store-upload-*` 内容。

设备先检查目录签名，再检查应用 ID、版本、下载摘要和包内文件。上架更新需递增三段式版本号。签名验证不提供进程隔离，请审阅应用源码。禁止将私钥、实际源地址、账号或服务器日志加入 Git。
