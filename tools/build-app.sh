#!/bin/bash
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
app=$(realpath "$1")
if [[ -f "$app/lib/miniz.c" && ! -s "$app/assets/gbk.bin" && "$app" = "$here/apps/reader" ]]; then
    python3 "$here/tools/reader-assets.py" --gbk-only
fi
if [[ "$app" = "$here/apps/cloud" || "$app" = "$here/apps/starrail" ]]; then
    test -s "$app/assets/worker" || { echo "Missing native stream worker. See docs/CLOUD.md" >&2; exit 1; }
fi
if [[ "$app" = "$here/apps/mira" ]]; then
    for f in icon.png assets/yachiyo.bin assets/pet.bin assets/yachiyo.json; do
        test -s "$app/$f" || { echo "Supply authorized pet assets first: $f" >&2; exit 1; }
    done
fi
flags=("-ffile-prefix-map=$here=." "-ffile-prefix-map=$app=./app" -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard -marm)
if [[ -z "${G2_HOST:-}${G2_SDK:-}${G2_APP_SDK:-}" ]]; then
    bash "$here/tools/prepare-app.sh" --cached
    prefix=arm-linux-gnueabihf-
    sdk="$here/build/portable"
    flags+=("-I$here/vendor/app/include")
else
    if [[ -n "${G2_HOST:-}" ]]; then
        host=$(realpath "$G2_HOST")
    elif [[ -n "${G2_SDK:-}" ]]; then
        host=$(realpath "$G2_SDK/buildroot/output/latest/host")
    else
        host=$(realpath "$HOME/arm-buildroot-linux-gnueabihf_sdk-buildroot")
    fi
    prefix="$host/bin/arm-linux-"
    sdk="${G2_APP_SDK:-$here/build}"
    if [[ -z "${G2_APP_SDK:-}" && ! -e "$sdk/libglasslv.so" && -f "$here/build/app-sdk/libglasslv.so" ]]; then
        sdk="$here/build/app-sdk"
    fi
    test "$("${prefix}gcc" -dumpmachine)" = arm-buildroot-linux-gnueabihf
fi
inc="$sdk/include"
test -f "$inc/lvgl/lvgl.h" && test -f "$sdk/libglasslv.so" || {
    echo 'Missing LVGL. See docs/APPS.md or unset G2_HOST G2_APP_SDK G2_SDK.' >&2; exit 1
}
shopt -s nullglob
src=("$app"/*.c "$app"/*.cpp "$app"/lib/*.c "$app"/lib/*.cpp)
[ ${#src[@]} -gt 0 ]
cc="${prefix}gcc"
mkdir -p "$app/build"
objs=()
for f in "${src[@]}"; do
    c="${prefix}gcc"; std=gnu11
    if [[ "$f" = *.cpp ]]; then
        c="${prefix}g++"; cc="$c"; std=c++17
        command -v "$c" >/dev/null || { echo "Missing $c. See docs/APPS.md" >&2; exit 1; }
    fi
    obj="$app/build/${#objs[@]}-$(basename "$f").o"
    extra=()
    if [[ "$f" = *.cpp ]]; then extra=(-fno-gnu-unique);fi
    "$c" "${flags[@]}" "${extra[@]}" -std="$std" -Os -Wall -Wextra -fPIC -ffunction-sections -fdata-sections -I"$here/sdk" -I"$inc/lvgl" -I"$app/lib" -DLV_CONF_INCLUDE_SIMPLE -D_FILE_OFFSET_BITS=64 -c "$f" -o "$obj"
    objs+=("$obj")
done
"$cc" "${flags[@]}" -Os -Wall -Wextra -fPIC -shared -Wl,-z,defs,-z,noexecstack -I"$here/sdk" -I"$inc/lvgl" -DLV_CONF_INCLUDE_SIMPLE -D_FILE_OFFSET_BITS=64 \
 "${objs[@]}" -Wl,--gc-sections -L"$sdk" -lglasslv -lm -Wl,--as-needed -lcurl -lpthread -lturbojpeg -lasound -o "$app/build/app.so"
"${prefix}nm" -D --defined-only "$app/build/app.so" | grep -w glass_app_v1 >/dev/null
"${prefix}strip" "$app/build/app.so"
python3 "$here/tools/check-abi.py" "${prefix}readelf" "$app/build/app.so"
python3 "$here/tools/gapp.py" pack "$app"
