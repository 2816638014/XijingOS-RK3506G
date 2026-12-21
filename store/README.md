# 自建应用商店

从仓库根目录运行。先编译 [apps.json](apps.json) 中列出的应用。默认清单只发布墨汀和哔哩轻看，其他应用可以显式添加。准备 Python 3 和 OpenSSL 3。

```bash
cp store/sources.example.txt store/sources.txt
python3 store/publish.py --export
python3 store/server.py
```

首次发布生成本地 Ed25519 签名私钥和公钥。私钥只留在发布主机，安全离线备份。公钥和 `sources.txt` 由系统构建者部署到目标的 `/usr/lib/glass/`。已有设备若信任另一把公钥，会拒绝新签名。不要关闭验签。

默认只监听回环地址的 18706 端口。USB 调试连接可用 `adb reverse tcp:18706 tcp:18706`。局域网使用 `python3 store/server.py --lan 主机私网地址/前缀长度`，在设备选择同一网络中的服务器。互联网部署请使用 HTTPS 静态站点，只上传工具输出的 `build/store-upload-*` 内容。

设备先检查目录签名，再检查应用 ID、版本、下载摘要和包内文件。上架更新需递增三段式版本号。签名验证不提供进程隔离，请审阅应用源码。禁止将私钥、实际源地址、账号或服务器日志加入 Git。
