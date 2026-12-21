#!/bin/bash
set -eu
SDK=$PWD
U=$(cd "$(dirname "$0")"/.. && pwd)
L=$(realpath buildroot/output/latest)
I=$L/staging/usr/include
F=$SDK/output/g2-glass
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
H=$L/host/bin
export G2_SDK=$SDK
A=$U/apps/cloud
# A separate build tree per port revision keeps existing SDK objects intact.
key=$(cat "$A/port/linux.patch" "$A/port/one.sh" "$A/port/logger.hpp" "$0" | sha256sum | cut -c1-12)
D="$F/xijing-cloud-$key"; Y="$D/ys"
mkdir -p "$D"/{obj,inc/borealis/core,ys}
test -s "$F/ff/lib/libavcodec.a" || bash "$U/tools/ffmpeg.sh"
test -s "$U/build/libglasslv.so" || { echo 'Build GlassDesk with tools/build.sh first'; exit 2; }
if ! test -f "$D/deps.ok"; then
(
cd "$U/vendor"
sha256sum -c <<'EOF'
582d17e9c70c0e386a6e15726e0f83988460b084310ac10e5c80e664798ef8cf  ys-native.tar.gz
c9b32b4253be5ae63d1ff16eea06b94b5f0f2951b7a02aceef58e3a3ce49c51f  opus-1.4.tar.gz
EOF
)
cd "$Y"
python3 - "$U" "$D" <<'PY'
from pathlib import Path
import tarfile,sys
u,d=map(Path,sys.argv[1:])
with tarfile.open(u/'vendor/ys-native.tar.gz') as t:
 for m in t:
  if not m.isfile(): continue
  p=m.name.partition('/')[2]
  if not p or '..' in Path(p).parts or Path(p).is_absolute():continue
  if p.startswith(('app/src/','extern/libpeer/')) or p in ['LICENSE','CMakeLists.txt']:
   if Path(p).suffix.lower() in ('.jpg','.png','.gif','.mp4','.exe','.a','.nro'):continue
   dest=d/'ys'/p
  elif p.startswith(('extern/borealis/library/include/borealis/extern/nlohmann/','extern/borealis/library/include/borealis/extern/tinyxml2/','extern/borealis/library/lib/extern/tinyxml2/tinyxml2.cpp')):
   dest=d/'inc'/p.split('/',3)[3]
  else:continue
  dest.parent.mkdir(exist_ok=True,parents=True)
  dest.write_bytes(t.extractfile(m).read())
PY
patch -p1 --binary --batch --fuzz=0 < "$A/port/linux.patch"
if grep -Eq '^#define MBEDTLS_(NO_PLATFORM_ENTROPY|TEST_NULL_ENTROPY)' extern/libpeer/third_party/mbedtls/include/mbedtls/mbedtls_config.h;then echo 'Invalid platform entropy configuration';exit 2;fi
cp "$A/port/logger.hpp" "$D/inc/borealis/core/logger.hpp"
export PYTHONPATH=/usr/lib/python3/dist-packages
T="$Y/extern/libpeer/third_party"
for name in mbedtls libsrtp usrsctp;do
 cmake -S "$T/$name" -B "$D/$name" -DCMAKE_TOOLCHAIN_FILE="$L/host/share/buildroot/toolchainfile.cmake" -DPython3_EXECUTABLE=/usr/bin/python3 -DPYTHON_EXECUTABLE=/usr/bin/python3 -DCMAKE_BUILD_TYPE=MinSizeRel -DCMAKE_INSTALL_PREFIX="$D/dist" -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DTEST_APPS=OFF -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF -DGEN_FILES=ON -Dsctp_build_programs=OFF -Dsctp_inet6=OFF -Dsctp_werror=OFF > "$D/$name.log" 2>&1 && cmake --build "$D/$name" --parallel 10 --target install >> "$D/$name.log" 2>&1 || { tail -12 "$D/$name.log"; exit 1; }
done;ls "$D/dist/lib"
( cd ..; tar xzf "$U/vendor/opus-1.4.tar.gz";cd opus-1.4;CC="$H/arm-linux-gcc" AR="$H/arm-linux-ar" RANLIB="$H/arm-linux-ranlib" CFLAGS="-O3 -fPIC -ffunction-sections -fdata-sections" ./configure --host=arm-linux --enable-fixed-point --disable-shared --enable-static --disable-extra-programs --disable-doc --prefix="$D/dist" >../opus.log 2>&1 && make -j10 install >>../opus.log 2>&1 || { tail -16 ../opus.log; exit 1; };ls ../dist/lib )
touch "$D/deps.ok"
fi
cd "$Y"
cd "$Y/extern/libpeer/src";export D H 
printf '%s\n' *.c|grep -Ev '^(peer_signaling|ssl_transport)\.c' |xargs -P8 -n1 bash -c 'f=$1;out=$D/obj/$f.o; if test -s "$out" && test "$out" -nt "$f";then exit;fi; "$H/arm-linux-gcc" -std=gnu11 -Os -fPIC -fvisibility=hidden -ffunction-sections -fdata-sections -I. -I"$D/dist/include" -I../third_party/cJSON -D_GNU_SOURCE -c "$f" -o "$out" > "$out.log" 2>&1 || { head -6 "$out.log";exit 1; }' bash
cd "$Y"
"$H/arm-linux-gcc" -Os -fPIC -DMBEDTLS_TIMING_C -I../dist/include -c extern/libpeer/third_party/mbedtls/library/timing.c -o ../obj/rk-timing.o
export D H F Y; cd "$Y/app/src"
printf '%s\n' mihoyo/*.cpp WebSocketClient.cpp http_client.cpp webrtc/shared.cpp "$D/inc/lib/extern/tinyxml2/tinyxml2.cpp" |grep -Ev 'media_pipeline' |xargs -P9 -n1 bash "$A/port/one.sh"
A="$U/apps/cloud";mkdir -p "$A/assets"; cd "$Y";
python3 - "$U" <<'PY'
from pathlib import Path
import sys
s=(Path(sys.argv[1])/'src/media.cpp').read_text()
s=s[:s.index('vector<Entry> files;')]+s[s.index('static pair<int,int> fit'):s.index('bool load') if 'bool load' in s[s.index('static pair<int,int> fit'):] else s.index('struct Dma')].split('\n}')[0]+'\n}\nstatic int heap=-1;\n'+s[s.index('struct Dma'):s.index('namespace av{\natomic<bool> active')]
s=s.replace('int heap=open("/dev/dma_heap/linux,cma",O_RDWR|O_CLOEXEC);','').replace('close(heap);','')
Path('../converter.inc').write_text(s)
PY
"$H/arm-linux-g++" -std=gnu++20 -Os -ffunction-sections -fdata-sections -Wno-psabi -D_FILE_OFFSET_BITS=64 -I"$Y/app/src" -I"$D/inc" -I"$D/inc/include" -I"$Y/extern/libpeer/src" -I"$D/dist/include" -I"$F/ff/include" -I"$D" -I"$U/src" -I"$I/lvgl" -DLV_CONF_INCLUDE_SIMPLE -I"$I/libdrm" -I"$I/rga" -I"$U/sdk" -I"$U/vendor/sonic" -I"$I/freetype2" "$A/port/worker.cpp" "$D"/obj/*.o -Wl,--gc-sections,-z,noexecstack -L"$D/dist/lib" -L"$F/ff/lib" -L"$F/dav-out/lib" -lavformat -lavcodec -lswscale -lavutil -lswresample -ldav1d -lrga -lasound -lopus -lusrsctp -lsrtp2 -lmbedtls -lmbedx509 -lmbedcrypto -lcurl -lssl -lcrypto -lz -latomic -lpthread -ldl -lm -o "$D/worker" >"$D/link.log" 2>&1 || { grep -E "error:|undefined reference" "$D/link.log"|head -14|cut -c1-250;tail -3 "$D/link.log"|cut -c1-160; exit 1; }
"$H/arm-linux-strip" -o "$A/assets/worker" "$D/worker";ls -lh "$A/assets/worker"
bash "$U/tools/build-app.sh" "$A"
