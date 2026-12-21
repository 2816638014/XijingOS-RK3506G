#!/bin/bash
set -eu
SDK=$PWD
U=$(cd "$(dirname "$0")"/.. && pwd)
L=$(realpath buildroot/output/latest)
I=$L/staging/usr/include
F=$SDK/output/g2-glass
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
C="$L/host/bin/arm-linux-g++"
flags=(-std=c++17 -O2 -Wall -Wextra -Wno-misleading-indentation -Wno-deprecated-declarations -ffunction-sections -fdata-sections -D_FILE_OFFSET_BITS=64 -I"$F/ff/include" -I"$I/lvgl" -DLV_CONF_INCLUDE_SIMPLE -I"$I/libdrm" -I"$I/rga" -I"$U/sdk" -I"$U/vendor/sonic" -I"$I/freetype2")
mkdir -p "$U/build/obj" "$U/build"
bash "$U/tools/prepare-sdk.sh"
"$L/host/bin/arm-linux-gcc" -O3 -ffunction-sections -fdata-sections -c "$U/vendor/sonic/sonic.c" -o "$U/build/obj/sonic.o"
"$L/host/bin/arm-linux-gcc" -O2 -ffunction-sections -fdata-sections -c "$U/apps/bili/lib/cJSON.c" -o "$U/build/obj/cjson.o"
cd "$U/src"
for f in *.cpp; do
 obj="$U/build/obj/${f%.*}.o"
 if [ "$f" -nt "$obj" ] || [ "$U/sdk/glass.h" -nt "$obj" ] || [ "$U/sdk/glass_scroll.hpp" -nt "$obj" ] || find . -maxdepth 1 \( -name "*.inc" -o -name "*.hpp" \) -newer "$obj" -print -quit | grep -q .; then
   "$C" "${flags[@]}" -c "$f" -o "$obj"
 fi
done
"$C" -Wl,--gc-sections,-z,noexecstack -o "$U/build/glassdesk" "$F"/obj/*.o -L"$F/ff/lib" -lavformat -lavcodec -lswresample -lswscale -lavutil -L"$U/build" -lglasslv -ldrm -lasound -lturbojpeg -lpng -lz -lpthread -ldl -lm -lrga -lwpa_client -L"$F/dav-out/lib" -ldav1d -lssl -lcrypto -lcurl -lfreetype
"$L/host/bin/arm-linux-strip" "$U/build/glassdesk"
ls -l "$U/build/glassdesk"
