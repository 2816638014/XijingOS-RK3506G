"""Create, cross-compile and install GlassDesk apps from Windows or WSL."""
from pathlib import Path
import sys,subprocess,os,json,shutil
BASE=Path(__file__).resolve().parent
sys.path.insert(0,str(BASE/'tools'))
sys.dont_write_bytecode=True
from gapp import identifier, install, unpack, remove, device, shell, BASE as APPS
def build(folder):
    p=Path(folder).resolve(strict=True)
    rel=os.path.relpath(p,BASE).replace('\\','/')
    cmd=['bash','tools/build-app.sh',rel]
    if os.name=='nt':cmd=['wsl.exe','-d',os.environ.get('G2_WSL','Ubuntu-22.04'),'--exec',*cmd]
    subprocess.run(cmd,check=True,cwd=BASE)
    meta=json.loads((p/'app.json').read_text('utf-8-sig'))
    return p/'build'/(identifier(meta['id'])+'-'+meta['version']+'.gapp')
def main(args):
    (BASE/'build').mkdir(exist_ok=True)
    if len(args)==3 and args[0]=='new':
        id=identifier(args[1]);name=args[2]
        if not name.strip() or len(name)>16 or not name.isprintable():raise ValueError('Invalid name')
        p=BASE/'apps'/id;p.mkdir(parents=True,exist_ok=False)
        (p/'assets').mkdir()
        for f in ('icon.png','main.c'):shutil.copyfile(BASE/'example'/'counter'/f,p/f)
        (p/'app.json').write_text(json.dumps(dict(id=id,name=name,version='1.0.0',abi=1,background=dict(keep_alive=True,playback=False,screen_off=False,run=False)),ensure_ascii=False,indent=2)+'\n',encoding='utf8')
        print(p)
    elif len(args)==2 and args[0] in ('build','run'):
        pkg=build(args[1])
        if args[0]=='run':install(pkg)
    elif len(args)==2 and args[0]=='install':install(args[1])
    elif len(args)==2 and args[0]=='check':print(unpack(args[1])[0])
    elif len(args)==2 and args[0]=='remove':remove(args[1])
    elif args==['list']:
        device()
        print(shell('for p in '+APPS+'/*; do [ -f "$p/app.json" ] || continue; echo "$(basename "$p") $(cat "$p/version") $(cat "$p/name")"; done'))
    else:sys.exit('python glass.py new ID NAME | build DIR | run DIR | check FILE | install FILE | list | remove ID')
if __name__=='__main__':
    try:main(sys.argv[1:])
    except subprocess.CalledProcessError as e:
        print((e.stderr or b'').decode('utf8','replace').strip(),file=sys.stderr)
        sys.exit('Failed. Check the SDK, ADB connection, storage and whether the app is still running.')
    except (ValueError,KeyError,OSError) as e:sys.exit(str(e))
