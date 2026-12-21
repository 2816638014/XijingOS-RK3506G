#!/bin/bash
# Run from the configured Rockchip SDK root. No device access.
set -euo pipefail
U=$(cd "$(dirname "$0")/.." && pwd)
L=$(realpath buildroot/output/latest)
D="$L/build/lvgl-9.1/CMakeFiles/lvgl.dir"
I="$L/staging/usr/include/lvgl"
B="$U/build"
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
C="$L/host/bin/arm-linux-gcc"
test "$("$C" -dumpmachine)" = arm-buildroot-linux-gnueabihf
test -d "$D" && test -f "$I/lv_conf.h" || { echo 'Build the matching LVGL 9.1 BSP first.'; exit 1; }
echo "3b3194b382d7f2023b371d3562bf6905ef76768c3cb6d468296b86b5d9cf127c  $I/lv_conf.h" | sha256sum -c - || {
  echo 'LVGL configuration differs from this target. Check the board SDK and configuration.' >&2
  exit 1
}
mkdir -p "$B/include"
mapfile -d '' -t objs < <(find "$D" -type f -name '*.o' ! -path '*/display/rkadk/*' -print0 | sort -z)
(("${#objs[@]}" > 0))
"$C" -shared -Wl,-soname,libglasslv.so -Wl,-z,defs,-z,noexecstack -o "$B/libglasslv.so.new" "${objs[@]}" -lfreetype -lpng -lz -lm -lpthread
"$L/host/bin/arm-linux-strip" "$B/libglasslv.so.new"
cp -RL "$I" "$B/include/"
mv "$B/libglasslv.so.new" "$B/libglasslv.so"
echo "SDK ready: $B"
