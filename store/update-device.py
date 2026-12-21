"""Upgrade only the store helper and defaults on a trusted development board."""
import hashlib,subprocess,os,shlex
from pathlib import Path

root=Path(__file__).resolve().parents[1]
adb=['adb']+(['-s',os.environ['ANDROID_SERIAL']] if os.getenv('ANDROID_SERIAL') else [])
def shell(cmd):
    return subprocess.check_output(adb+['shell',cmd]).decode().strip()
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main():
    helper=root/'system/glass-store'
    key=root/'store/official.pub'
    sources=root/'store/official-sources.txt'
    pin='d726044614143f662b57dde6463103f564e98506581b752d339c1a1a095816a3'
    if digest(key)!=pin or shell('sha256sum /usr/lib/glass/publisher.pub').split()[0]!=pin:
        raise SystemExit('Different publisher. No change.')
    old=shell('sha256sum /usr/bin/glass-store').split()[0]
    if old not in {digest(helper),'95603d799791211442cdf30113e00bcde9dff15b273fa33d4755712c2525b6f6'}:
        raise SystemExit('Unknown store build. No change.')
    shell('test -s /usr/share/glass/web-ca.pem && test -f /usr/lib/glass/sources.txt && test -x /usr/bin/glassdesk')
    for f,name in [(helper,'glass-store'),(sources,'sources.txt')]:
        dst='/run/xijing-'+name
        subprocess.run(adb+['push',str(f),dst],check=True)
        if shell('sha256sum '+dst).split()[0]!=digest(f):raise SystemExit('ADB copy mismatch')
    code="""
from pathlib import Path
import os,sys,runpy
src=Path('/run/xijing-sources.txt')
app=Path('/run/xijing-glass-store')
s=runpy.run_path(str(app))
assert s['OFFICIAL']==src.read_text().splitlines()[0]
cfg=Path('/usr/lib/glass/sources.txt')
dst=Path('/usr/bin/glass-store')
hosts=list(dict.fromkeys([s['OFFICIAL']]+[h.strip() for h in cfg.read_text().splitlines()
    if h.strip() and h.strip() not in (s['USB'],s['OFFICIAL'])][:2]+[s['USB']]))
for path,data,mode in [(dst,app.read_bytes(),0o755),(cfg,('\\n'.join(hosts)+'\\n').encode(),0o644)]:
    if data==path.read_bytes():continue
    tmp=path.with_name(path.name+'.next')
    with tmp.open('xb') as out:
        out.write(data)
        os.fchmod(out.fileno(),mode)
        out.flush()
        os.fsync(out.fileno())
    os.replace(tmp,path)
os.sync()
src.unlink()
app.unlink()
print('Defaults updated, sources:',len(hosts),'custom override:',Path('/userdata/.glass-store-url').exists())
"""
    print(shell('python3 -IB -c '+shlex.quote(code)))
    if shell('sha256sum /usr/bin/glass-store').split()[0]!=digest(helper):raise SystemExit('Readback failed')
if __name__=='__main__':main()
