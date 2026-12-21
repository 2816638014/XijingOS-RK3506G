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
key=$(cat "$A/port/linux.patch" "$A/port/one.sh" "$A/port/logger.hpp" "$U/tools/build-cloud.sh" | sha256sum | cut -c1-12)
D="$F/xijing-cloud-$key"; Y="$D/ys"
# The peer stack is shared. Only the worker entry and LVGL plugin select the game.
if [[ ! -f "$D/deps.ok" || ! -s "$D/obj/launch_flow.cpp.o" || ! -s "$D/converter.inc" ]];then
  bash "$U/tools/build-cloud.sh"
fi
R="$U/apps/starrail"
mkdir -p "$R/assets" "$R/build"
cp "$A/assets/LICENSE.txt" "$R/assets/LICENSE.txt"
# Keep all Genshin objects and upstream files intact. Reuse the C transport stack.
BASE=$D
variant=$(cat "$R/profile.py" "$R/app.json" | sha256sum | cut -c1-12)
D="$F/xijing-rail-$key-$variant"
Y="$D/ys"
mkdir -p "$D/obj" "$Y/app"
if [[ ! -e "$D/ready" ]]; then
  ln -sfn "$BASE/inc" "$D/inc"
  ln -sfn "$BASE/dist" "$D/dist"
  ln -sfn "$BASE/ys/extern" "$Y/extern"
  cp -r "$BASE/ys/app/src" "$Y/app/"
  python3 "$R/profile.py" "$Y/app/src"
  touch "$D/ready"
fi
cp "$BASE/converter.inc" "$D/converter.inc"
export D H F Y
cd "$Y/app/src"
printf '%s\n' mihoyo/*.cpp | grep -v 'media_pipeline' | xargs -P7 -n1 bash "$A/port/one.sh"
objs=("$D"/obj/*.cpp.o)
for file in "$BASE"/obj/*.o; do
  if [[ ! -f "$D/obj/$(basename "$file")" ]]; then objs+=("$file"); fi
done
if [[ "${1:-}" == --objects ]]; then exit 0; fi
cd "$Y"
"$H/arm-linux-g++" -DGLASS_STARRAIL=1 -std=gnu++20 -Os -ffunction-sections -fdata-sections -Wno-psabi -D_FILE_OFFSET_BITS=64 -I"$Y/app/src" -I"$D/inc" -I"$D/inc/include" -I"$Y/extern/libpeer/src" -I"$D/dist/include" -I"$F/ff/include" -I"$D" -I"$U/src" -I"$I/lvgl" -DLV_CONF_INCLUDE_SIMPLE -I"$I/libdrm" -I"$I/rga" -I"$U/sdk" -I"$U/vendor/sonic" -I"$I/freetype2" "$A/port/worker.cpp" "${objs[@]}" -Wl,--gc-sections,-z,noexecstack -L"$D/dist/lib" -L"$F/ff/lib" -L"$F/dav-out/lib" -lavformat -lavcodec -lswscale -lavutil -lswresample -ldav1d -lrga -lasound -lopus -lusrsctp -lsrtp2 -lmbedtls -lmbedx509 -lmbedcrypto -lcurl -lssl -lcrypto -lz -latomic -lpthread -ldl -lm -o "$D/worker-rail" >"$D/link-rail.log" 2>&1 || { grep -E "error:|undefined reference" "$D/link-rail.log"|head -14|cut -c1-250;tail -3 "$D/link-rail.log"|cut -c1-160; exit 1; }
"$H/arm-linux-strip" -o "$R/assets/worker" "$D/worker-rail";ls -lh "$R/assets/worker"
python3 "$R/icon.py"
bash "$U/tools/build-app.sh" "$R"
