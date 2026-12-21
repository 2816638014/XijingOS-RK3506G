#!/bin/bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
app=$(realpath "$1")
if [[ -f "$app/lib/miniz.c" && ! -s "$app/assets/gbk.bin" && "$app" = "$here/apps/reader" ]]; then
    echo "Generate the reader character table with python3 tools/reader-assets.py first" >&2
    exit 1
fi
if [[ "$app" = "$here/apps/mira" ]]; then
    for f in icon.png assets/yachiyo.bin assets/pet.bin assets/yachiyo.json; do
        test -s "$app/$f" || { echo "Supply authorized pet assets first: $f" >&2; exit 1; }
    done
fi
if [[ -n "${G2_HOST:-}" ]]; then
    host=$(realpath "$G2_HOST")
elif [[ -n "${G2_SDK:-}" ]]; then
    host=$(realpath "$G2_SDK/buildroot/output/latest/host")
else
    host=$(realpath "$HOME/arm-buildroot-linux-gnueabihf_sdk-buildroot")
fi
sdk="${G2_APP_SDK:-$here/build}"
if [[ -z "${G2_APP_SDK:-}" && ! -e "$sdk/libglasslv.so" && -f "$here/build/app-sdk/libglasslv.so" ]]; then
    sdk="$here/build/app-sdk"
fi
inc="$sdk/include"
test -f "$inc/lvgl/lvgl.h" || { echo "See docs/VENDOR.md to prepare LVGL 9.1"; exit 1; }
test "$("$host/bin/arm-linux-gcc" -dumpmachine)" = arm-buildroot-linux-gnueabihf
test -f "$sdk/libglasslv.so" || { echo "See docs/VENDOR.md to prepare LVGL 9.1"; exit 1; }
shopt -s nullglob
src=("$app"/*.c "$app"/*.cpp "$app"/lib/*.c "$app"/lib/*.cpp)
[ ${#src[@]} -gt 0 ]
cc="$host/bin/arm-linux-gcc"
mkdir -p "$app/build"
objs=()
for f in "${src[@]}"; do
    c="$host/bin/arm-linux-gcc"; std=gnu11
    if [[ "$f" = *.cpp ]]; then c="$host/bin/arm-linux-g++"; cc="$c"; std=c++17;fi
    obj="$app/build/${#objs[@]}-$(basename "$f").o"
    extra=()
    if [[ "$f" = *.cpp ]]; then extra=(-fno-gnu-unique);fi
    "$c" "${extra[@]}" -std="$std" -Os -Wall -Wextra -fPIC -ffunction-sections -fdata-sections -I"$here/sdk" -I"$inc/lvgl" -I"$app/lib" -DLV_CONF_INCLUDE_SIMPLE -D_FILE_OFFSET_BITS=64 -c "$f" -o "$obj"
    objs+=("$obj")
done
"$cc" -Os -Wall -Wextra -fPIC -shared -Wl,-z,defs,-z,noexecstack -I"$here/sdk" -I"$inc/lvgl" -DLV_CONF_INCLUDE_SIMPLE -D_FILE_OFFSET_BITS=64 \
 "${objs[@]}" -Wl,--gc-sections -L"$sdk" -lglasslv -lm -Wl,--as-needed -lcurl -lpthread -lturbojpeg -lasound -o "$app/build/app.so"
"$host/bin/arm-linux-nm" -D --defined-only "$app/build/app.so" | grep -w glass_app_v1 >/dev/null
"$host/bin/arm-linux-strip" "$app/build/app.so"
python3 "$here/tools/gapp.py" pack "$app"
