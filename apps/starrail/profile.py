"""Apply the CN cloud client metadata only to the isolated Star Rail tree."""
from pathlib import Path
import json, sys
version=json.loads(Path(__file__).with_name('app.json').read_text(encoding='utf-8'))['version']
root = Path(sys.argv[1]) / 'mihoyo'
def replace(name, pairs):
    p = root / name
    data = p.read_text()
    for before, after in pairs:
        if data.count(before) != 1:
            raise RuntimeError('unexpected source revision: '+name)
        data=data.replace(before,after)
    p.write_text(data)
replace('production_profile.hpp',[('"6.2.0.25", "4.6.0", 8','"6.2.0.25", "4.7.0", 8')])
for name in ('signaling_client.cpp','web_control_channel.cpp'):
    replace(name,[('Origin: https://ys.mihoyo.com','Origin: https://sr.mihoyo.com')])
replace('rtc_session.cpp',[('info.device_gpu="NVIDIA Tegra X1";','info.device_gpu="RGA2";')])
replace('sdk_device_fingerprint.cpp',[
    ('"browserScreenSize","921600"', '"browserScreenSize","409920"'),
    ('"packageName","GlassDesk-Cloud"', '"packageName","glass.starrail"'),
    ('"packageVersion","2.54.0"', '"packageVersion",'+json.dumps(version))])
