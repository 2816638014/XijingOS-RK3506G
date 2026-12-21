from pathlib import Path
import sys
from zipfile import ZipFile,ZIP_DEFLATED
import struct
base=Path(__file__).resolve().parents[1]
p=base/'apps/reader'
(p/'assets').mkdir(exist_ok=True,parents=True)
d=base/'build/books';d.mkdir(exist_ok=True)
buf=bytearray()
for first in range(129,255):
    for last in range(64,255):
        try:c=bytes((first,last)).decode('gbk')
        except UnicodeError:c='�'
        buf.extend(struct.pack('<H',ord(c)))
(p/'assets/gbk.bin').write_bytes(buf)
if '--gbk-only' in sys.argv: sys.exit(0)
from PIL import Image,ImageDraw
d=base/'build/books';d.mkdir(exist_ok=True,parents=True)
im=Image.new('RGBA',(320,320))
mask=Image.new('L',(320,320)); ImageDraw.Draw(mask).rounded_rectangle((0,0,319,319),80,fill=255)
g=ImageDraw.Draw(im)
for i in range(320):g.line((0,i,320,i),fill=(255,176-i//4,67-i//7))
im.putalpha(mask)
for k in (-1,1):
    g.polygon([(160+k*x,y) for x,y in [(7,106),(26,95),(62,85),(100,86),(100,227),(60,225),(26,232),(7,242)]], fill='white')
    for y in (125,152,179):g.line([(160+k*32,y),(160+k*58,y-7),(160+k*80,y-7)],fill='#ffb775',width=6)
if not (p/'icon.png').exists():im.resize((80,80),Image.Resampling.LANCZOS).save(p/'icon.png')
sample="""星港书简
第一章　潮声
　　傍晚，海风从旧码头吹过来。书店门口挂着一枚小小的黄铜铃，门一开，响声就落在每一张书页上。
　　On the shelf, a small lantern waited.
　　こんにちは、世界。読書の時間です。
　　符号与表情　★ → ♪ ☃ 😀 📚 🚀
　　我把最后一封信翻了个面，在空白处画了一条船。

"""
more="""　　窗边的猫伸了个懒腰。远处，缓慢的汽笛声和潮水一起漫过石阶，信纸上的小船仿佛也动了起来。
　　有人在地图背后写道，岛上只有一条路，沿着海边一直走，就能找到那座亮着灯的车站。"""
(d/'Glass-Letters.txt').write_text(sample+('\n\n'+more)*22,encoding='utf8')
(d/'Glass-GBK.txt').write_bytes(('海边的旧书店\r\n简体中文旧编码阅读测试。\r\n'+more*10).encode('gbk'))
with ZipFile(d/'Glass-Lighthouse.epub','w') as z:
    z.writestr('mimetype','application/epub+zip')
    def add(n,s):z.writestr(n,s.encode('utf8'),compress_type=ZIP_DEFLATED)
    add('META-INF/container.xml','<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container" version="1.0"><rootfiles><rootfile full-path="OEBPS/package.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
    add('OEBPS/package.opf','''<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>灯塔来信</dc:title><dc:identifier id="id">urn:glass:lighthouse</dc:identifier><dc:language>zh</dc:language><meta property="dcterms:modified">2026-12-19T00:00:00Z</meta></metadata><manifest><item id="one" href="Text/a.xhtml" media-type="application/xhtml+xml"/><item id="two" href="Text/b.xhtml" media-type="application/xhtml+xml"/><item id="toc" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/></manifest><spine><itemref idref="one"/><itemref idref="two"/></spine></package>''')
    add('OEBPS/nav.xhtml','<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"><head><title>目录</title></head><body><nav epub:type="toc"><ol><li><a href="Text/a.xhtml">灯塔</a></li><li><a href="Text/b.xhtml">归航</a></li></ol></nav></body></html>')
    for f,title,body in [('a','第一章　灯塔','灯光穿过雨幕，照在海面上。\n'+sample.split('潮声')[1]),('b','第二章　归航','翌日清晨，小船回到了港湾。\n　　The End.  🌙')]:
        add('OEBPS/Text/'+f+'.xhtml','<html xmlns="http://www.w3.org/1999/xhtml"><head><title>'+title+'</title></head><body><h1>'+title+'</h1><p>'+body.replace('\n','</p><p>')+'</p></body></html>')
