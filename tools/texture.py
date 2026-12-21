"""Offline procedural UI textures and glass controls. Source units: 480 x 854."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont
import numpy as np, math, struct
P=Path(__file__).resolve().parents[1]
A=P/'assets'; G=P/'build/share';G.mkdir(parents=True,exist_ok=True)
W,H=480,854
def save(im,name):
    im=im.convert('RGBA')
    (G/(name+'.argb')).write_bytes(struct.pack('<II',*im.size)+im.tobytes('raw','BGRA'))
def c(col):
    if isinstance(col,str): return np.array(bytes2(col),float)
    return np.array(col,float)
def bytes2(s):return list(bytes.fromhex(s))
def mix(a,b,t):
    f=np.clip(t,0,1)[...,None];return a*(1-f)+b*f
def texture(z):return Image.fromarray(np.clip(z,0,255).astype('uint8'))
def halo(x,y,a,b,w,h):return np.exp(-((x-a)/w)**2-((y-b)/h)**2)
y,x=np.mgrid[0:H,0:W];x=x/W;y=y/H
bg=mix(c('12265b'),c('596ac2'),.86*x+.55*y)
bg=mix(bg,c('4fcbef'),.79*halo(x,y,-.12,.29,.63,.24))
bg=mix(bg,c('ffadc3'),.96*halo(x,y,.95,.27,.50,.21))
# Refracting ribbons cut across the wallpaper.
def wave(bg,edge,deep,light,thick,angle):
    d=(y-edge)*H
    base=mix(c(deep),c(light),np.exp(-np.maximum(d,0)/thick))
    base+=42*np.sin(x*3.1+angle)[...,None]*np.array([.45,.75,1])
    base+=np.exp(-(d/3.8)**2)[...,None]*34+np.exp(-(d/1.15)**2)[...,None]*65
    return mix(bg,base,np.clip(.55+d/1.3,0,1))
bg=wave(bg,.41-.24*x+.105*np.sin(2.7*x+1.3),'303b99','ffaaad',100,1.6)
bg=wave(bg,.50-.23*x+.112*np.sin(3*x+.78),'232579','ac96ff',112,2.2)
bg=wave(bg,.51-.085*x+.14*np.sin(3.3*x-.43),'121951','67c7ff',74,.2)
bg=wave(bg,.61-.18*x+.145*np.sin(3.8*x-.73),'18255c','6891ff',97,1.8)
bg=wave(bg,.78-.053*x+.117*np.sin(3.8*x-.50),'08183e','2673c9',55,-.6)
bg=wave(bg,.90-.13*x+.1*np.sin(4.2*x-.55),'081739','2e5296',55,-2.1)
bg+=np.random.default_rng(12).normal(0,0.62,(H,W,1))
wall=texture(bg).convert('RGBA')
def glass(im,rect,r,shade='274472',tint=.47):
    l,t,w,h=rect
    yy,xx=np.mgrid[0:h,0:w]
    u=abs(xx-(w-1)/2)-(w/2-r);v=abs(yy-(h-1)/2)-(h/2-r)
    d=r-np.hypot(np.maximum(u,0),np.maximum(v,0))-np.minimum(np.maximum(u,v),0)
    crop=np.array(im.filter(ImageFilter.GaussianBlur(17)))[:,:,:3].astype(float)
    shift=10*np.exp(-np.maximum(d,0)/6)
    z=crop[np.clip((t+yy+shift*np.sign(yy-h/2)).astype(int),0,H-1),np.clip((l+xx+shift*np.sign(xx-w/2)).astype(int),0,W-1)]
    z=mix(z,c(shade),np.full_like(xx,tint,dtype=float))
    z+=((1-yy/h)*12+6*np.cos(xx/w*3.4)+10*np.exp(-d.clip(0)/8))[...,None]
    edge=np.exp(-((d-.8)/.84)**2)*(.22+.63*(.5+.5*np.cos(xx/w*5+yy/h*2)))
    z=mix(z,c('fcffff'),edge)
    mask=Image.fromarray((np.clip(d+.45,0,1)*255).astype('uint8'))
    shadow=Image.new('RGBA',im.size);shadow.paste((1,7,37,70),(l,t+7,l+w,t+h+7),mask)
    im.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(12)))
    im.paste(texture(z),(l,t),mask)
save(wall,'wall')
home=wall.copy()
glass(home,(22,263,436,118),34,'293464',.50)
glass(home,(18,710,444,104),50,'5168ac',.47)
save(home,'home')
blur=wall.filter(ImageFilter.GaussianBlur(46))
blur=Image.blend(blur,Image.new('RGBA',(W,H),'#090e22'),.69)
save(blur,'blur')
panel=wall.filter(ImageFilter.GaussianBlur(32))
panel=Image.blend(panel,Image.new('RGBA',(W,H),'#101732'),.53)
for q in [(22,126,212,110),(246,126,212,110),(22,258,436,201),(22,481,436,136),(22,638,436,126)]:glass(panel,q,34,'6272a3',.28)
save(panel,'panel')
scale=4
def sc(q):return tuple(round(z*scale) for z in q)
def rect(q,r,col):dr.rounded_rectangle(sc(q),int(r*scale),fill=col)
def circle(a,b,r,col):dr.ellipse(sc((a-r,b-r,a+r,b+r)),fill=col)
def line(q,w,col):
    q=[sc(t) for t in q];dr.line(q,fill=col,width=round(w*scale),joint='curve')
    for a,b in [q[0],q[-1]]:
        r=w*scale/2;dr.ellipse((a-r,b-r,a+r,b+r),fill=col)
def poly(q,col):dr.polygon([sc(t) for t in q],fill=col)
def arc(q,a,b,w,col):dr.arc(sc(q),a,b,fill=col,width=int(w*scale))
def start(size=80):
    global im,dr
    im=Image.new('RGBA',(size*scale,)*2);dr=ImageDraw.Draw(im)
def done(name,sz=80):
    a=im.resize((sz,sz),Image.Resampling.LANCZOS);save(a,name);return a
def tile(a,b):
    global im,dr
    start()
    Y,X=np.mgrid[0:320,0:320]/320
    z=mix(c(a),c(b),.18*X+.85*Y)
    z+=halo(X,Y,.14,.04,.62,.60)[...,None]*25
    rect((.5,.5,79.5,79.5),22,'white')
    mask=im.getchannel('A')
    im=texture(z).convert('RGBA');im.putalpha(mask)
    dr=ImageDraw.Draw(im);dr.rounded_rectangle(sc((1,1,79,79)),22*scale,outline='#ffffff75',width=3)
white='#ffffff'
tile('4ec7ff','453bd2')
for i,col in [(0,'#9deaff'),(1,'#d8f7ff'),(2,white)]:
    poly([(23+i*5,17+i*2),(23+i*5,63-i*2),(57+i*3,40)],col)
line([(34,24),(34,56)],4,white)
done('video')
tile('ffffff','e6ebfa')
for i,col in enumerate(['ffac13','ff6442','ec3379','9558ed','3192fc','0bc8de','39c469','b8d629']):
    a=math.pi*i/4
    layer=Image.new('RGBA',im.size); d=ImageDraw.Draw(layer)
    d.rounded_rectangle(sc((30,8,50,37)),10*scale,fill='#'+col+'d5')
    im.alpha_composite(layer.rotate(-i*45,resample=Image.Resampling.BICUBIC))
circle(40,40,5,white);done('photo')
tile('282735','080a13')
for i,h in enumerate([6,17,10,27,41,23,51,19,32,13,7]):
    a=10+6*i;line([(a,40-h/2),(a,40+h/2)],3.5,'#ff4668' if 3<=i<=7 else white)
done('rec')
tile('ff688c','df164b')
poly([(30,22),(60,16),(60,26),(30,32)],white)
for a,b in [(32,55),(58,50)]:
    line([(a,b),(a,b-30)],4.6,white)
    dr.ellipse(sc((a-16,b-5,a+2,b+9)),fill=white)
done('music')
tile('7ccfff','1074ec')
rect((10,19,39,53),6,'#a6e6ff');rect((10,25,70,61),7,'#cceaff')
rect((10,30,70,64),7,white);done('files')
tile('4d586c','151f32')
for i in range(4):
    a=25+i%2*30;b=25+i//2*30
    circle(a,b,13,'#ff9935' if i%2 else '#626c81')
    if i in [0,1]:line([(a-6,b),(a+6,b)],2.4,white)
    if i==0:line([(a,b-6),(a,b+6)],2.4,white)
    if i==2:
        for j in [1,-1]:line([(a-4,b-4*j),(a+4,b+4*j)],2.6,white)
    if i==3:
        for j in [-3,3]:line([(a-5,b+j),(a+5,b+j)],2.6,white)
done('calc')
tile('ffbc35','fb5423')
circle(40,43,24,white);circle(40,43,20,'#ff7c21')
line([(40,43),(40,27)],3.5,white);circle(40,43,3,white)
rect((33,10,47,15),2,white);line([(57,23),(61,19)],3.7,white);done('timer')
tile('46e3cb','058896')
circle(40,32,18,white);rect((30,36,50,53),4,white)
rect((32,57,48,61),2,white);rect((35,64,45,67),2,white)
line([(29,31),(33,25),(39,22)],2.5,'#65dcca');done('light')
# Glass record sleeve
tile('ff946e','6132b4')
for k in range(24,2,-1):circle(46,40,k,'#361946' if k%2 else '#271741')
circle(46,40,10,'#ff896e');circle(46,40,2,'#542352')
for k in range(7):arc((-25,29+k*5,69,106+k*3),183,359,2,'#ffd9ce')
done('sleeve')
for name in 'wifi nowifi sun gear volume muted play pause next back down up plus stop mic arrow charge photoSymbol list cancel check'.split():
    start()
    if name in ('wifi','nowifi'):
        for r in [35,24,13]:arc((40-r,59-r,40+r,59+r),220,320,6,white)
        circle(40,59,4,white)
        if name=='nowifi':line([(14,14),(66,66)],5,white)
    if name=='sun':
        circle(40,40,15,white)
        for i in range(8):
            a=math.pi*i/4
            line([(40+r*math.cos(a),40+r*math.sin(a)) for r in [22,28]],4,white)
    if name=='gear':
        for i in range(8):
            a=math.pi*i/4
            line([(40+r*math.cos(a),40+r*math.sin(a)) for r in [20,26]],8,white)
        circle(40,40,23,white);circle(40,40,17,(0,0,0,0));circle(40,40,11,white);circle(40,40,6,(0,0,0,0))
    if name in ('volume','muted'):
        poly([(12,32),(24,32),(40,18),(40,62),(24,48),(12,48)],white)
        if name=='volume':
            for r in (16,27):arc((34-r,40-r,34+r,40+r),310,410,5,white)
        else:
            for j in (-1,1):line([(49,40-j*9),(66,40+j*9)],4,white)
    if name in ('play','next'):
        poly([(21,14),(21,66),(64,40)],white)
        if name=='next':rect((59,16,66,64),2,white)
    if name=='pause':
        for a in (21,47):rect((a,16,a+13,64),3,white)
    if name=='back':line([(49,17),(26,40),(49,63)],6,white)
    if name=='arrow':line([(32,23),(49,40),(32,57)],5,white)
    if name=='down':line([(18,31),(40,49),(62,31)],6,white)
    if name=='up':line([(18,49),(40,31),(62,49)],6,white)
    if name=='stop':rect((20,20,60,60),6,white)
    if name=='plus':
        for i in (-1,1):line([(40-11*(1+i),40-11*(1-i)),(40+11*(1+i),40+11*(1-i))],5,white)
    if name=='mic':
        rect((30,10,50,49),10,white);arc((20,18,60,58),0,180,5,white);line([(40,57),(40,69)],5,white)
    if name=='charge':poly([(48,4),(17,45),(37,45),(29,76),(63,31),(43,31)],white)
    if name=='list':
        for b in [22,40,58]:circle(16,b,3,white);line([(28,b),(62,b)],4,white)
    if name=='cancel':
        for i in (-1,1):line([(21,40-19*i),(59,40+19*i)],5,white)
    if name=='check':line([(14,40),(33,58),(65,22)],6,white)
    if name!='photoSymbol':done(name,48)
# Small demo image set generated from the original wallpaper geometry.
for i,base in enumerate([wall,Image.fromarray(np.roll(np.array(wall),1,axis=2)[:,:,:3]),Image.fromarray(np.array(wall)[::-1,:,2::-1])]):
    if i==1:base=Image.fromarray(np.array(wall)[:,:,[2,0,1]])
    base.convert('RGB').save(P/'build'/('Aurora-%d.jpg'%(i+1)),quality=93)
