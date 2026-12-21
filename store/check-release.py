"""Check a signed release directory on Linux with libcrypto.so.3. No network."""
import io,runpy,sys,tempfile
from pathlib import Path
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
from gapp import sha,need,unpack

def check(folder):
    s=runpy.run_path(str(root/'system/glass-store'))['verify'].__globals__
    with tempfile.TemporaryDirectory() as tmp:
        s['master']=Path(tmp)
        (Path(tmp)/'publisher.pub').write_bytes((root/'store/official.pub').read_bytes())
        catalog=(folder/'catalog.v1').read_bytes()
        apps=s['verify'](catalog)
        try:s['verify'](bytes([catalog[0]^1])+catalog[1:])
        except ValueError:pass
        else:raise ValueError('accepted modified signature')
        need(apps,'empty catalog')
        def load(name,limit,digest,release):
            need(release==tag,'mixed releases')
            data=(folder/name).read_bytes()
            need(len(data)==limit and sha(data)==digest,name)
            return io.BytesIO(data)
        s['fetch']=load
        tag=next(iter(apps.values()))[0]['release']
        for ident,(m,icon) in apps.items():
            meta,files=unpack(s['package'](m))
            need(all(meta[k]==m[k] for k in ('name','version','id')) and
                 files['icon.png']==icon and sum(map(len,files.values()))==m['body'],ident)
            print(tag,ident,m['version'],m['size'])
        allow=s['allowed_redirect']
        src=s['OFFICIAL']+'/catalog.v1'
        dst=src.replace('latest/download','download/'+tag)
        cdn='https://release-assets.githubusercontent.com/github-production-release-asset/example'
        need(allow(src,dst) and allow(dst,cdn),'GitHub redirects')
        for url in [cdn.replace('https:','http:'),cdn.replace('.com/','.com.example/'),
                    cdn.replace('.com/','.com@other.example/'),dst.replace('XijingOS','other')]:
            need(not allow(src,url),'unsafe redirect')
        need(not allow(s['USB']+'/catalog.v1',cdn),'local redirect')
if __name__=='__main__':check(Path(sys.argv[1]))
