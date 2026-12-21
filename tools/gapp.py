"""GlassDesk package manager. Only install trusted native code."""
import sys, json, hashlib, re, zipfile, subprocess, struct, tempfile, secrets, os
from pathlib import Path
BASE='/userdata/GlassApps'
ADB=['adb']+(['-s',os.environ['ANDROID_SERIAL']] if os.getenv('ANDROID_SERIAL') else [])
def need(test,msg):
    if not test: raise ValueError(msg)
def identifier(s):
    need(isinstance(s,str) and re.fullmatch(r'[a-z][a-z0-9_-]*(?:\.[a-z][a-z0-9_-]*)+',s) and len(s)<=64,'invalid reverse-domain app id')
    return s
def sha(data): return hashlib.sha256(data).hexdigest()
def pathok(f):
    need(f in ('app.json','app.so','icon.png') or (f.startswith('assets/') and len(f)<181 and all(re.fullmatch('[a-zA-Z0-9_-][a-zA-Z0-9._-]*',s) and not s.endswith('.') for s in f.split('/'))),'unsafe asset path')
def validate(files):
    need(len(files)<=200 and sum(map(len,files.values()))<=10*1024**2,'package too large')
    for f in files:pathok(f)
    meta=json.loads(files['app.json'].decode('utf-8-sig'))
    identifier(meta['id'])
    need(type(meta['abi']) is int and meta['abi']==1,'ABI must be 1')
    need(re.fullmatch(r'\d{1,4}\.\d{1,4}\.\d{1,4}',meta['version']),'expected x.y.z')
    need(0<len(meta['name'])<=16 and meta['name'].isprintable() and meta['name'].strip(),'invalid name')
    bg=meta.get('background',{})
    need(isinstance(bg,dict) and all(k in ('keep_alive','playback','screen_off','run') and type(v) is bool for k,v in bg.items()),'invalid background declaration')
    need(not any(bg.values()) or bg.get('keep_alive') is True,'background capabilities require keep_alive')
    b=files['app.so']
    if bg.get('keep_alive'):
        need(b'glass_release_v1\0' in b and b'glass_state_v1\0' in b,'missing lifecycle exports')
    need(len(b)>52 and b[:6]==b'\x7fELF\x01\x01' and struct.unpack_from('<HH',b,16)==(3,40) and struct.unpack_from('<I',b,36)[0]&0x400 and b'glass_app_v1\0' in b,'expected ARM32 hard-float app.so, glass_app_v1')
    b=files['icon.png']
    need(b[:8]==b'\x89PNG\r\n\x1a\n' and struct.unpack_from('>II',b,16)==(80,80),'icon.png must be 80x80')
    return meta
def pack(folder):
    p=Path(folder)
    files={k:(p/k).read_bytes() for k in ('app.json','icon.png')}
    files['app.so']=(p/'build/app.so').read_bytes()
    for f in (p/'assets').rglob('*'):
        if f.is_file():files[f.relative_to(p).as_posix()]=f.read_bytes()
    m=validate(files)
    out=p/'build'/(m['id']+'-'+m['version']+'.gapp')
    files['sha256.json']=json.dumps({k:sha(v) for k,v in files.items()},sort_keys=True).encode()
    with zipfile.ZipFile(out,'w',compression=zipfile.ZIP_DEFLATED) as z:
        for f,b in sorted(files.items()):z.writestr(f,b)
    print('Built',out)
def unpack(p):
    with zipfile.ZipFile(p) as z:
        names=z.namelist()
        need(len(names)<=201 and len(set(s.lower() for s in names))==len(names) and sum(i.file_size for i in z.infolist())<=11*1024**2,'duplicate or oversized files')
        files={k:z.read(k) for k in names}
    hashes=json.loads(files.pop('sha256.json'))
    need(hashes=={k:sha(b) for k,b in files.items()},'checksum mismatch')
    return validate(files),files
def adb(*args):
    return subprocess.check_output(ADB+list(map(str,args)),timeout=90,stderr=subprocess.PIPE).decode('utf8','replace').replace('\r','').strip()
def shell(s):return adb('shell','set -e; '+s)
def device():
    need(shell("test -x /usr/bin/glassdesk && test -e /usr/lib/libglasslv.so && grep -q ' /userdata ' /proc/mounts && echo OK")=='OK','GlassDesk or userdata unavailable')
    shell('mkdir -p '+BASE+'; test ! -L '+BASE)
def idle(id):
    shell("for p in $(pidof glassdesk || :); do if grep -Fq '"+BASE+"/"+id+"/app.so' /proc/$p/maps || tr '\\000' '\\n' < /proc/$p/cmdline | grep -Fxq '"+id+"'; then echo 'Close app first' >&2; exit 1; fi; done")
def install(p):
    m,files=unpack(p)
    id=m['id'];device();idle(id)
    for k in ('name','abi','version'):files[k]=(str(m[k])+'\n').encode()
    dst=BASE+'/'+id
    need(int(shell("df -k /userdata | awk 'END {print $4}'"))*1024>sum(map(len,files.values()))+1048576,'insufficient internal storage')
    tmp=BASE+'/.stage-'+secrets.token_hex(8)
    shell('mkdir -m 700 '+tmp)
    try:
        with tempfile.TemporaryDirectory(dir=Path(__file__).resolve().parent.parent/'build') as td:
            src=Path(td)/'payload'
            for f,b in files.items():
                src.write_bytes(b)
                dstfile=tmp+'/'+f
                if '/' in f:shell('mkdir -p '+dstfile.rsplit('/',1)[0])
                adb('push',src,dstfile)
                need(shell('sha256sum '+dstfile).split()[0]==sha(b),'device verification failed: '+f)
        idle(id)
        shell(f"test ! -L {dst}; if [ -e {dst} ]; then test -f {dst}/app.json; fi; chmod -R go-rwx {tmp}; chmod 700 {tmp}/app.so; sync; /usr/bin/glassdesk --publish {tmp.split('/')[-1]} {id}; sync")
    finally:
        shell('rm -rf '+tmp)
    print('Installed',id,m['version'])
def remove(id):
    identifier(id);device();idle(id)
    dst=BASE+'/'+id
    shell(f'test ! -L {dst}; test -f {dst}/app.json; test -f {dst}/app.so; rm -rf {dst}; sync')
    print('Removed',id,'(data retained)')
if __name__=='__main__':
    if len(sys.argv)==2 and sys.argv[1]=='list':
        device()
        print(shell('for a in '+BASE+'/*; do [ -f "$a/version" ] || continue; echo "$(basename "$a") $(cat "$a/version") $(cat "$a/name")"; done'))
    elif len(sys.argv)==3 and sys.argv[1] in ('install','pack','remove','check'):
        {'pack':pack,'install':install,'remove':remove,'check':lambda p: print(unpack(p)[0])}[sys.argv[1]](sys.argv[2])
    else:sys.exit('gapp.py pack DIR | check FILE.gapp | install FILE.gapp | list | remove ID')
