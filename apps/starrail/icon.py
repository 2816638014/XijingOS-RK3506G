"""Render an original 80px night train emblem without host graphics dependencies."""
from pathlib import Path
import struct, zlib, math
def chunk(tag, data):
    return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
def pixel(x,y):
    if math.hypot(max(abs(x-40)-21,0),max(abs(y-40)-21,0))>19:return (0,0,0,0)
    glow=math.exp(-((x-54)**2+(y-19)**2)/460)
    sky=(20+60*glow+y*.5,27+49*glow+y*.25,67+103*glow+y*.9)
    for cx,cy,r in ((52,22,15),(19,30,5),(31,16,2),(68,36,2),(63,59,3),(10,49,1)):
        if (abs(x-cx)/r)**.6+(abs(y-cy)/r)**.6<1:return (255,241,195,255)
    if 12<x<68 and 35<y<68:
        t=(y-35)/33
        path=51-32*t*t
        w=1+12*t
        d=abs(x-path)
        if abs(d-w)<.65+1.6*t or (d<w and min(abs(y-k) for k in [39,43,48,55,64])<1):
            return (213,228,255,255)
    return (*sky,255)
buf=bytearray()
for y in range(80):
    buf.append(0)
    for x in range(80):
        samples=[pixel(x+(i+.5)/4,y+(j+.5)/4) for i in range(4) for j in range(4)]
        buf.extend(round(sum(v)/16) for v in zip(*samples))
Path(__file__).with_name("icon.png").write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',80,80,8,6,0,0,0))+chunk(b'IDAT',zlib.compress(buf,9))+chunk(b'IEND',b''))
