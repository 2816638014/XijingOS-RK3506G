"""Publish selected .gapp packages into a flat, signed, static repository."""
from pathlib import Path
import argparse,base64,hashlib,json,os,subprocess,sys,tempfile
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
import gapp
here=root/'store'
def run(*args):
    return subprocess.check_output(['openssl',*map(str,args)])
def build(export=False,tag=None,signing_key=None):
    import re
    key=here/'private'/'publisher.pem'
    trust=here/'publisher.pub'
    pub=here/'public'
    manifest=here/'apps.json'
    if tag or signing_key:
        gapp.need(tag and re.fullmatch(r'v[0-9]{1,4}\.[0-9]{1,4}\.[0-9]{1,4}',tag) and
                  signing_key and signing_key.is_file(),'supply --release vX.Y.Z and --signing-key FILE')
        key=signing_key
        trust=here/'official.pub'
        gapp.need(gapp.sha(trust.read_bytes())=='d726044614143f662b57dde6463103f564e98506581b752d339c1a1a095816a3','official public key')
        manifest=here/'release-apps.json'
        pub=root/'build'/('release-'+tag)
        gapp.need(not export and not pub.exists(),'release folder must be new, omit --export')
    else:key.parent.mkdir(mode=0o700,exist_ok=True)
    pub.mkdir(parents=True,exist_ok=True)
    if not key.exists():
        if trust.exists():raise SystemExit('Original publisher key missing. Do not rotate silently.')
        run('genpkey','-algorithm','ED25519','-out',key)
        key.chmod(0o600)
    der=run('pkey','-in',key,'-pubout','-outform','DER')
    if len(der)!=44 or der[:12].hex()!='302a300506032b6570032100':raise ValueError('Expected Ed25519')
    if trust.exists() and trust.read_bytes()!=der[-32:]:raise ValueError('Publisher mismatch')
    if not tag:trust.write_bytes(der[-32:])
    entries={}
    for item in json.loads(manifest.read_text(encoding='utf8')):
        file=(here/item['package']).resolve()
        gapp.need(root in file.parents and file.suffix=='.gapp','package outside GlassDesk')
        blob=file.read_bytes()
        import io
        meta,files=gapp.unpack(io.BytesIO(blob))
        app=meta['id']
        gapp.need(app not in entries and len(entries)<64 and len(files['icon.png'])<=49152,'duplicate or too many apps or oversized icon')
        desc=item['description'].strip()
        gapp.need(0<len(desc)<=140 and desc.isprintable(),'invalid description')
        h=gapp.sha(blob)
        entries[app]=dict(id=app,name=meta['name'],version=meta['version'],size=len(blob),body=sum(map(len,files.values())),sha=h,
                          description=desc,icon=base64.b64encode(files['icon.png']).decode())
        if tag:entries[app]['release']=tag
        target=pub/((app+'-'+meta['version'] if tag else h)+'.gapp')
        if not target.exists() or gapp.sha(target.read_bytes())!=h:
            tmp=target.with_suffix('.part');tmp.write_bytes(blob);os.replace(tmp,target)
        print(meta['id'],meta['version'],len(blob))
    raw=json.dumps(dict(format=1,apps=list(entries.values())),ensure_ascii=False,separators=(',',':')).encode()
    if len(raw)>1024*1024:raise ValueError('catalog too large')
    with tempfile.TemporaryDirectory(dir=here) as tmp:
        message=Path(tmp)/'catalog';message.write_bytes(raw)
        sig=run('pkeyutl','-sign','-rawin','-inkey',key,'-in',message)
        assert len(sig)==64
        prepared=pub/'catalog.partial'
        prepared.write_bytes(sig+raw)
        os.replace(prepared,pub/'catalog.v1')
    print('Published',len(entries),'apps. Upload only the current catalog and referenced .gapp files.')
    if export:
        import shutil
        target=root/'build'/('store-upload-'+gapp.sha(sig+raw)[:16])
        if target.exists():
            expected={'catalog.v1'}|{m['sha']+'.gapp' for m in entries.values()}
            gapp.need(not target.is_symlink() and {p.name for p in target.iterdir()}==expected,'unexpected upload folder contents')
            for name in expected:
                f=target/name
                gapp.need(f.is_file() and not f.is_symlink() and f.read_bytes()==(pub/name).read_bytes(),'export changed')
            print('Verified existing upload folder:',target)
            return
        target.mkdir()
        for m in entries.values():
            name=m['sha']+'.gapp'
            shutil.copyfile(pub/name,target/name)
            gapp.need(gapp.sha((target/name).read_bytes())==m['sha'],'export mismatch')
        (target/'catalog.v1').write_bytes(sig+raw)
        print('Upload folder:',target)
if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--export',action='store_true',help='Create a new static upload directory containing only current releases')
    parser.add_argument('--release',help='Official GitHub release tag vX.Y.Z')
    parser.add_argument('--signing-key',type=Path,help='Existing official Ed25519 signing key outside the checkout')
    args=parser.parse_args()
    build(args.export,args.release,args.signing_key)
