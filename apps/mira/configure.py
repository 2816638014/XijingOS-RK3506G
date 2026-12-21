"""Configure all three DeepSeek endpoints over USB. The key is never an argv value."""
import argparse, getpass, json, re, subprocess, sys
p=argparse.ArgumentParser()
p.add_argument('-s','--serial',required=True)
args=p.parse_args()
adb=['adb','-s',args.serial]
root='/userdata/.glass-accounts/glass.mira'
def shell(cmd,**kwargs):
    return subprocess.run(adb+['shell','-T',cmd],check=True,stdout=subprocess.PIPE,**kwargs).stdout
shell('test -f /userdata/GlassApps/glass.mira/app.so && test -d '+root+' && test ! -L '+root)
if not sys.stdin.isatty():sys.exit('Run interactively in a terminal')
key=getpass.getpass("DeepSeek API key (hidden): ").strip()
if not re.fullmatch(r'sk-[A-Za-z0-9_-]{12,240}',key):sys.exit('Invalid key format')
def service(endpoint,model):
    return dict(url='https://api.deepseek.com/'+endpoint,model=model,key=key)
cfg=dict(asr=service('v1/tools/asr','deepseek-asr'),chat=service('chat/completions','deepseek-flash'),
         tts=service('v1/tools/tts','deepseek-tts'),voice='stella',spoken=True,format='pcm')
data=json.dumps(cfg,separators=(',',':')).encode()
shell('cd '+root+' && umask 077 && set -C && cat >config.incoming && chmod 600 config.incoming && '
      'test "$(wc -c <config.incoming)" -eq '+str(len(data))+' && mv -f config.incoming config.json',input=data)
print('Configured on device. Close the app from recents and open it again.')
