from pathlib import Path
from collections import defaultdict
import sys,shutil
P=Path(__file__).resolve().parent.parent
sys.path.insert(0,str(P/'build/host'))
from pypinyin import pinyin,Style
d=defaultdict(str)
for x in range(0xb0,0xf8):
 for y in range(0xa1,0xff):
    try:c=bytes((x,y)).decode('gb2312')
    except UnicodeDecodeError:continue
    for k in pinyin(c,style=Style.NORMAL,heteronym=True)[0]:
        if k.isascii() and k.isalpha() and c not in d[k]:d[k]+=c
for row in 'ni你呢妮泥拟逆 hao好号浩豪中 zhong中种重众钟 guo国过果锅 wo我握窝卧们 men们门闷 tian天田填甜 ta他她它塔 de的得德 shi是时事十使市世式试室实你 jie界接节解街借 zai在再载灾 ai爱哎艾唉 shang上商尚伤 wang网王往忘望网 lu路录陆鲁露 yin音因引印银 pin拼品频贫聘 dian电点店典垫 nao脑闹恼 na哪那拿纳 li里理力立李例离好 cheng成程城称承乘 xu序需许续须需新 xin新心信欣辛 yong用永拥勇泳 hu户护湖胡呼 ming名明命鸣 xie谢写些鞋协 le了乐勒 ma吗妈马嘛码你 ce测侧册策 jian键见件建间简检健剑坚键盘 pan盘判盼潘攀 zi字子自资紫姿入 ru入如乳儒汝 shu输书数属树熟 h hua话化花华画 huan欢换还环缓迎 ying应英影迎营硬用 feng风封峰丰锋 bu不部步布补 zhi之只知至制质值置直指志纸智支止治执址职植志织'.split():
    k=''.join(t for t in row if t.isascii())
    if k in d:d[k]=''.join(dict.fromkeys(c for c in row[len(k):]+d[k] if c in d[k]))
(P/'assets/pinyin.txt').write_text(''.join(k+' '+d[k]+'\n' for k in sorted(d)),encoding='utf8')
for lic in (P/'build/host').glob('pypinyin-*.dist-info/**/LICENSE*'):
 if lic.is_file():shutil.copyfile(lic,P/'assets/pypinyin-LICENSE.txt')
print(len(d),len(set(''.join(d.values()))))
