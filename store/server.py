"""Read-only PC store. Serve just the current catalog and referenced packages."""
from pathlib import Path
from http.server import ThreadingHTTPServer,BaseHTTPRequestHandler
import json,sys,threading,ipaddress,argparse,re,shutil
folder=Path(__file__).resolve().parent/'public'
class Handler(BaseHTTPRequestHandler):
    def log_message(self,*args):pass
    def do_HEAD(self):self.send(False)
    def do_GET(self):self.send(True)
    def send(self,body):
        ip=ipaddress.ip_address(self.client_address[0])
        if not ip.is_loopback and ip not in self.server.allowed:
            self.send_error(403);return
        name=self.path[1:] if self.path.startswith('/') else ''
        if name!='catalog.v1' and not re.fullmatch(r'[a-z0-9_.-]{1,90}\.gapp',name):
            self.send_error(404);return
        if name!='catalog.v1':
            current=json.loads((folder/'catalog.v1').read_bytes()[64:])
            listed={(x['id']+'-'+x['version'] if x.get('release') else x['sha'])+'.gapp'
                    for x in current['apps']}
            if name not in listed:
                self.send_error(404);return
        path=folder/name
        if path.is_symlink() or not path.is_file():self.send_error(404);return
        self.connection.settimeout(20)
        with path.open('rb') as f:
            self.send_response(200)
            self.send_header('Content-Type','application/octet-stream')
            self.send_header('Cache-Control','no-store')
            self.send_header('Content-Length',str(f.seek(0,2)));f.seek(0)
            self.end_headers()
            if body:shutil.copyfileobj(f,self.wfile)
if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('--lan',default='127.0.0.1/32')
    p.add_argument('--port',type=int,default=18706)
    p.add_argument('--folder',type=Path,default=folder,help='Mirror a local release without a signing key')
    opt=p.parse_args()
    folder=opt.folder.resolve()
    link=ipaddress.ip_interface(opt.lan)
    if link.version!=4 or not link.network.is_private:raise ValueError('Use a private LAN')
    servers=[]
    for addr in sorted({str(link.ip),'127.0.0.1'}):
        s=ThreadingHTTPServer((addr,opt.port),Handler);s.allowed=link.network
        servers.append(s)
    for s in servers[1:]:threading.Thread(target=s.serve_forever,daemon=True).start()
    print('Glass Store',link,opt.port,flush=True)
    servers[0].serve_forever()
