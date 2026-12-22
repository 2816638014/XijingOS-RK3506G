#!/bin/bash
set -eu
U=$(cd "$(dirname "$0")/.." && pwd)
R=buildroot/board/vanxoak/hd_rk3506g_evm_nand
O=$R/fs-overlay
test -f "$O/usr/lib/modules/8821cu.ko" || { echo "Prepare the Wi-Fi driver in the board overlay first"; exit 3; }
for f in store/publisher.pub store/sources.txt assets/web-ca.pem assets/pinyin.txt assets/phrases.bin build/glassdesk build/libglasslv.so build/g2-power build/g2_cpufreq.ko build/g2_m0.ko build/g2_m0_keys.ko build/umtprd build/share/gear.argb apps/reader/build/glass.reader-1.4.2.gapp apps/bili/build/glass.bili-0.4.0.gapp; do
    test -s "$U/$f" || { echo "Missing $f"; exit 3; }
done
install -Dm755 "$U/system/g2-wifi" "$O/usr/bin/g2-wifi"
install -Dm755 "$U/system/zz-g2-wifi" "$O/etc/network/if-pre-up.d/zz-g2-wifi"
install -Dm644 "$U/system/asound.conf" "$O/etc/asound.conf"
install -Dm644 "$U/system/g2-volume.conf" "$O/etc/input-event-daemon.conf.d/g2-volume.conf"
for f in S03modules_init.sh S11glassdesk S36wifibt-init.sh S55g2-power; do install -Dm755 "$U/system/$f" "$O/etc/init.d/$f"; done
install -Dm755 "$U/system/glass-watch" "$O/usr/bin/glass-watch"
install -Dm755 "$U/system/g2-cpu" "$O/usr/bin/g2-cpu"
install -Dm755 "$U/system/g2-m0" "$O/usr/bin/g2-m0"
install -Dm755 "$U/system/g2-m0-keys" "$O/usr/bin/g2-m0-keys"
install -Dm644 "$U/build/g2_m0_keys.ko" "$O/usr/lib/modules/g2_m0_keys.ko"
install -Dm644 "$U/build/g2_m0.ko" "$O/usr/lib/modules/g2_m0.ko"
install -Dm755 "$U/system/g2-rgb" "$O/usr/bin/g2-rgb"
install -Dm644 "$U/system/g2-meter.h" "$R/g2-meter.h"
install -Dm644 "$U/system/g2-power.c" "$R/g2-power.c"
install -Dm755 "$U/build/g2-power" "$O/usr/bin/g2-power"
install -Dm644 "$U/build/g2_cpufreq.ko" "$O/usr/lib/modules/g2_cpufreq.ko"
install -Dm755 "$U/system/rk3506g2-post.sh" "$R/rk3506g2-post.sh"
install -Dm755 "$U/build/glassdesk" "$O/usr/bin/glassdesk"
install -Dm755 "$U/build/libglasslv.so" "$O/usr/lib/libglasslv.so"
for f in "$U"/assets/* "$U"/build/share/*.argb; do install -Dm644 "$f" "$O/usr/share/glass/$(basename "$f")"; done
install -Dm755 "$U/system/glass-install" "$O/usr/bin/glass-install"
install -Dm755 "$U/system/glass-store" "$O/usr/bin/glass-store"
install -Dm755 "$U/system/glass-files" "$O/usr/bin/glass-files"
for f in publisher.pub sources.txt; do install -Dm644 "$U/store/$f" "$O/usr/lib/glass/$f"; done
install -Dm755 "$U/system/glass-factory" "$O/usr/bin/glass-factory"
install -Dm644 "$U/tools/gapp.py" "$O/usr/lib/glass/gapp.py"
install -Dm755 "$U/build/umtprd" "$O/usr/bin/umtprd"
install -Dm755 "$U/system/usb/glass-usb" "$O/usr/bin/glass-usb"
install -Dm644 "$U/system/usb/glass.sh" "$O/etc/usbdevice.d/glass.sh"
install -Dm644 "$U/system/usb/usbmount.conf" "$O/etc/usbmount/usbmount.conf"
python3 - "$U" "$O" <<'PY'
import sys, pathlib
U,O=map(pathlib.Path,sys.argv[1:])
sys.path.insert(0,str(U/'tools'))
from gapp import unpack
for name,ver in [('reader','1.4.2'),('bili','0.4.0')]:
    m,files=unpack(U/f'apps/{name}/build/glass.{name}-{ver}.gapp')
    assert m['id']=='glass.'+name
    dst=O/'usr/share/glass-factory'/m['id']
    for k in ('name','version','abi'): files[k]=(str(m[k])+'\n').encode()
    for k,b in files.items():
        p=dst/k
        p.parent.mkdir(parents=True,exist_ok=True)
        p.write_bytes(b)
        p.chmod(0o755 if k=='app.so' else 0o644)
PY
