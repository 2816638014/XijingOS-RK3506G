"""Build the offline word index. Host only. See docs/BUILD.md for sources."""
from collections import defaultdict
from pathlib import Path
import hashlib, sys, struct, tarfile
root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root/'build/host'))
from pypinyin import lazy_pinyin

archive = root/'build/words/jieba.tar.gz'
if hashlib.sha256(archive.read_bytes()).hexdigest() != '055ca12f62674fafed09427f176506079bc135638a14e23e25be909131928db2':
    raise ValueError("Expected jieba 0.42.1 sdist")
with tarfile.open(archive) as pack:
    lines = pack.extractfile('jieba-0.42.1/jieba/dict.txt').read().decode().splitlines()
common = set(''.join(line.split()[1] for line in (root/'assets/pinyin.txt').read_text(encoding='utf8').splitlines()))
words = []
for line in lines:
    w, freq, *_ = line.split()
    if 2 <= len(w) <= 4 and set(w) <= common:
        words.append((int(freq), w))
words.sort(reverse=True)
extra = '你好 你好世界 谢谢 再见 早上好 晚安 朋友 测试 中国 世界 音乐 播放 播放器 录音 录音机 歌曲 听歌 视频 图片 相册 壁纸 手机 桌面 应用商店 输入法 中文 拼音 文件 文件夹 设置 无线网络 蓝牙 游戏 动画 动漫 电影 电视剧 电子书 小说 阅读 下载 搜索 登录 密码 账号 存储卡 关闭 打开 电池 电量 充电 原神 星铁 米哈游 小雾 撞地球 哔哩哔哩 弹幕 音量 亮度 耳机 单曲循环 顺序播放 今天 明天 天气 北京 上海 我们 开发板 工程师 程序员 计算机 计算器 自定义 计时器 任务 管理器 软件 照片 通知 消息 没问题 早安 谢谢你'.split()
groups = defaultdict(list)
for w in extra + [e[1] for e in words[:50000]]:
    k = ''.join(lazy_pinyin(w))
    if not (set(w) <= common and 2 <= len(k) <= 24 and k.isascii() and k.isalpha()):
        continue
    if w not in groups[k] and len(groups[k]) < 10:
        groups[k].append(w)
buckets = [bytearray() for i in range(26*26)]
for key, values in sorted(groups.items()):
    i = (ord(key[0])-97)*26+ord(key[1])-97
    buckets[i].extend((key+' '+' '.join(values)+'\n').encode())
offsets = [4+677*4]
for b in buckets:
    offsets.append(offsets[-1]+len(b))
out = root/'assets/phrases.bin'
out.write_bytes(b'GPY1'+struct.pack('<677I',*offsets)+b''.join(buckets))
for p in ['nihao','nihaoshijie','yinyue','yuanshen','shurufa','wenjian','bilibili']:
    print(p,groups[p][:3])
print(sum(map(len, groups.values())), 'words,',out.stat().st_size,'bytes, largest bucket',max(map(len,buckets)))
