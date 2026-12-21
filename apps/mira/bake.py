"""Convert the supplied archive or a local Cubism project to a GlassDesk pet."""
import sys, os, math, zipfile, io, json, struct
from pathlib import Path
APP=Path(__file__).resolve().parent
sys.path.insert(0,str(APP.parents[1]/'build/mira-py'))
from PIL import Image,ImageChops,ImageDraw,ImageFilter
import numpy as np
import pygame, live2d
from OpenGL import GL
custom=sys.argv[1].lower().endswith('.model3.json')
source=Path(sys.argv[1]).resolve()
scale,offset,split=4.65,-2.96,224
if custom:
    import argparse,shutil
    cli=argparse.ArgumentParser()
    cli.add_argument('model')
    cli.add_argument('--output',type=Path,default=APP/'build/Pet')
    cli.add_argument('--scale',type=float,default=scale)
    cli.add_argument('--offset',type=float,default=offset)
    cli.add_argument('--split',type=int,default=split)
    cli.add_argument('--preview',action='store_true')
    opt=cli.parse_args()
    scale,offset,split=opt.scale,opt.offset,opt.split
    if split%16 or not 96<=split<=352:cli.error('split must be a multiple of 16 within 96..352')
    destination=opt.output.resolve()
    if destination in (APP,APP/'assets'):cli.error('choose a separate output directory')
    destination.mkdir(parents=True,exist_ok=True)
    work=APP/'build/converter'
    work.mkdir(parents=True,exist_ok=True)
    os.chdir(work)
else:
    os.chdir(APP)
    destination=APP/'assets'
out=Path('build/yachiyo')
out.mkdir(parents=True,exist_ok=True)
if custom:
    refs=json.loads(source.read_text(encoding='utf-8-sig'))['FileReferences']
    def copy(name,filename,ext):
        p=(source.parent/name).resolve()
        if not p.is_relative_to(source.parent) or p.suffix.lower()!=ext:raise ValueError(name)
        shutil.copyfile(p,out/filename)
        return filename
    cfg={'Version':3,'FileReferences':dict(Moc=copy(refs['Moc'],'model.moc3','.moc3'),
          Textures=[copy(tex,'texture_%d.png'%i,'.png') for i,tex in enumerate(refs['Textures'])])}
    (out/'model.model3.json').write_text(json.dumps(cfg),encoding='utf8')
else:
  with zipfile.ZipFile(source) as z:
    base=next(i.rsplit('/',1)[0]+'/' for i in z.namelist() if i.endswith('/src/main/resources/static/live2d/yachiyo/yachiyo.model3.json'))
    for name in ['yachiyo.moc3','yachiyo.4096/texture_00.png','yachiyo.4096/texture_01.png']:
        p=out/name
        p.parent.mkdir(exist_ok=True)
        if not p.exists() or p.stat().st_size!=z.getinfo(base+name).file_size:p.write_bytes(z.read(base+name))
    cfg=json.loads(z.read(base+'yachiyo.model3.json'))
    for k in ['Physics','DisplayInfo','Expressions']:cfg['FileReferences'].pop(k,None)
    (out/'model.model3.json').write_text(json.dumps(cfg),encoding='utf8')
W,H=960,880
pygame.display.init()
pygame.display.gl_set_attribute(pygame.GL_ALPHA_SIZE,8)
pygame.display.set_mode((W,H),pygame.DOUBLEBUF|pygame.OPENGL|pygame.HIDDEN)
live2d.enableLog(False)
live2d.init()
live2d.glInit()
m=live2d.Model()
m.LoadModelJson('build/yachiyo/model.model3.json')
m.Resize(W,H)
m.SetAutoBlink(False)
m.SetAutoBreath(False)
print(m.GetCanvasSizePixel(),m.GetParamCount())
ids=set(m.GetParamIds())
aliases={'Angle_HeadX':'AngleX','Angle_HeadY':'AngleY','Angle_HeadZ':'AngleZ','Angle_BodyX':'BodyAngleX'}
def draw(settings):
    pygame.event.pump()
    m.ResetAllParameters()
    for name,v in settings.items():
        if 'Param'+name not in ids:name=aliases.get(name,name)
        if 'Param'+name in ids:m.SetSaveParamById('Param'+name,v)
    m.Update(0.03)
    GL.glViewport(0,0,W,H)
    live2d.clearBuffer()
    m.Draw()
    data=GL.glReadPixels(0,0,W,H,GL.GL_RGBA,GL.GL_UNSIGNED_BYTE)
    return Image.frombytes('RGBa',(W,H),data).transpose(Image.Transpose.FLIP_TOP_BOTTOM).convert('RGBA').resize((480,440),Image.Resampling.LANCZOS)
if '--probe' in sys.argv:
    for k in ['Angle_HeadX','Angle_HeadY','Angle_HeadZ','Angle_BodyX','MouthOpenY','MouthForm','EyeLOpen','Breath','ShairPhysics_L1']:
        n='Param'+k
        print(n,m.GetParamMinById(n),m.GetParamMaxById(n),m.GetParamDefaultById(n))
    m.SetScale(float(sys.argv[3]))
    m.SetOffset(0,float(sys.argv[4]))
    for i,params in enumerate([{},dict(EyeLOpen=0,EyeROpen=0,MouthOpenY=1,Angle_HeadX=10)]):
        im=draw(params)
        print(im.getbbox())
        im.save(f'build/probe{i}.png')
    del m
    live2d.dispose()
    pygame.quit()
    sys.exit(0)
def night():
    y,x=np.mgrid[:440,:480]
    glow=np.exp(-((x-258)**2+(y-248)**2)/47000)
    rgb=np.stack([23+glow*89+y*.12,25+glow*72+y*.065,66+glow*112+y*.08],axis=-1)
    im=Image.fromarray(rgb.astype('uint8'))
    d=ImageDraw.Draw(im,'RGBA')
    rng=np.random.default_rng(31)
    for i in range(97):
        a,b=map(int,rng.random(2)*[480,440])
        r=int(rng.uniform(6,29))
        if i%6==0:d.ellipse((a-r,b-r,a+r,b+r),fill=(238,186,251,18))
        elif i%8==0:d.polygon([(a,b-7),(a+1,b-1),(a+5,b),(a+1,b+1),(a,b+7),(a-1,b+1),(a-5,b),(a-1,b-1)],fill=(255,236,186,200))
        else:d.ellipse((a,b,a+1,b+1),fill=(242,222,253,119))
    for r in [192,197,223]:
        d.ellipse((240-r,221-r,240+r,221+r),outline=(255,219,176,87))
    return im
bg=night()
def render(params):
    im=draw(params)
    return Image.alpha_composite(bg.convert('RGBA'),im).convert('RGB')
def pack(f,im,box):
    x,y,r,b=box
    data=io.BytesIO()
    im.crop(box).save(data,'JPEG',quality=80,subsampling=2,optimize=True)
    buf=data.getvalue()
    f.write(struct.pack('<4HI',x,y,r-x,b-y,len(buf)))
    f.write(buf)
m.SetScale(scale)
m.SetOffset(0,offset)
if custom and opt.preview:
    for name,state in [('idle',{}),('blink',dict(EyeLOpen=0,EyeROpen=0)),('mouth',dict(MouthOpenY=1))]:
        render(state).save(destination/(name+'.png'))
    del m
    live2d.dispose()
    pygame.quit()
    sys.exit(0)
def pet():
    # Six poses bow from neutral. The remaining 19 lean towards a fingertip.
    with open('build/pet.bin','wb') as out:
        for i in range(25):
            h=min(1,(i+1)/7)
            lean=0 if i<6 else (i-15)/9
            params=dict(Angle_HeadX=13*lean,Angle_HeadY=-10*h+3*abs(lean),
                        Angle_HeadZ=11*lean-2*(1-h),Angle_BodyX=6*lean,
                        EyeLOpen=max(0,1-h*1.7),EyeROpen=max(0,1-h*1.7),
                        EyeLSmile=h,EyeRSmile=h,MouthForm=.48+h*.52,
                        MouthOpenY=.2*h+.26*abs(lean),Breath=.46*h,
                        Expression_3=h)
            for k in range(1,8):
                for side in 'LR':params['ShairPhysics_'+side+str(k)]=-6*lean
            im=render(params)
            if i in (0,3,6,15,24):im.save('build/pet%d.png'%i)
            b=io.BytesIO()
            im.save(b,'JPEG',quality=74,subsampling=2,optimize=True)
            data=b.getvalue()
            out.write(struct.pack('<I',len(data)))
            out.write(data)
        print('Pet bytes:',out.tell())
        assert out.tell()<(2000000 if custom else 1060000)
    if not custom:Path('build/pet.bin').replace('assets/pet.bin')
pet()
if '--pet-only' in sys.argv:
    del m
    live2d.dispose()
    pygame.quit()
    sys.exit(0)
count=180
with open('build/yachiyo.bin','wb') as f:
    f.write(struct.pack('<4sI',b'YCH1',count))
    for i in range(count):
        t=math.tau*i/count
        a,b=math.sin(t),math.sin(2*t)
        params=dict(Angle_HeadX=7*a,Angle_HeadZ=4*math.sin(t-.6),Angle_HeadY=2.8*b,
                    Angle_BodyX=2.8*a,EyeBallX=-.23*a,EyeBallY=-.065*b,
                    Breath=.5-.48*math.cos(2*t),MouthForm=.48)
        for k in range(1,8):
            for side in 'LR':params['ShairPhysics_'+side+str(k)]=3.8*math.sin(t-.13*k)
        im=render(params)
        if i%(count//4)==0:im.save('build/pose%d.png'%i)
        if i==0:
            icon=im.crop((96,72,384,360)).resize((80,80),Image.Resampling.LANCZOS)
            mask=Image.new('L',(80,80));ImageDraw.Draw(mask).rounded_rectangle((0,0,79,79),19,fill=255)
            icon.putalpha(mask)
            icon.save('icon.png')
        pack(f,im,(0,0,480,440))
        # Find per-pose disjoint rectangles. Align with JPEG blocks for seamless patches.
        for j in range(6):
            update=dict(EyeLOpen=[.48,0][j],EyeROpen=[.48,0][j]) if j<2 else dict(MouthOpenY=[.23,.46,.72,1][j-2])
            alt=render(dict(params,**update))
            diff=np.abs(np.asarray(im,dtype='int16')-np.asarray(alt,dtype='int16')).max(axis=2)
            ys,xs=np.where(diff>12)
            if not len(xs):raise ValueError('No visible eye/mouth change; check model parameters and scale')
            box=(xs.min()//16*16,ys.min()//16*16,(xs.max()//16+1)*16,min(440,(ys.max()//16+1)*16))
            if j<2:box=(box[0],box[1],box[2],min(split,box[3]))
            else:box=(box[0],max(split,box[1]),box[2],box[3])
            if box[1]>=box[3]:raise ValueError('Adjust --split between the eyes and mouth')
            pack(f,alt,box)
    print('Packed bytes:',f.tell())
    assert f.tell()<(15000000 if custom else 10000000)
if custom:
    shutil.copyfile('build/yachiyo.bin',destination/'idle.bin')
    shutil.copyfile('build/pet.bin',destination/'pet.bin')
    if not (destination/'role.json').exists():
        shutil.copyfile(APP/'role.example.json',destination/'role.json')
else:Path('build/yachiyo.bin').replace('assets/yachiyo.bin')
del m
live2d.dispose()
pygame.quit()
