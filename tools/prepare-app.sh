#!/bin/bash
# Generate the matching LVGL headers and link-only ARM libraries offline.
set -euo pipefail
export LC_ALL=C
U=$(cd "$(dirname "$0")/.." && pwd)
V="$U/vendor/app/buildroot"
A="$V/dl/lvgl/lvgl-9.1.tar.gz"
P="$V/package/lvgl/lvgl/9.1"
C=arm-linux-gnueabihf-gcc
for tool in "$C" cmake patch python3 tar sha256sum flock; do
  command -v "$tool" >/dev/null || { echo "Missing $tool. See docs/APPS.md" >&2; exit 1; }
done
[[ $("$C" -dumpmachine) == arm-linux-gnueabihf ]]
B="$U/build/portable"
mkdir -p "$B"
exec 9>"$B/.lock"
flock 9
stamp=$(cd "$U" && sha256sum tools/prepare-app.sh tools/app-links.py sdk/abi/*.exports \
  sdk/lvgl-9.1.cmake vendor/app/buildroot/package/lvgl/lvgl/9.1/*.patch | sha256sum)
if [[ ${1:-} == --cached && -f "$B/.ready" && $(cat "$B/.ready") == "$stamp" &&
      -s "$B/include/lvgl/lvgl.h" && -s "$B/libglasslv.so" && -s "$B/libcurl.so" &&
      -s "$B/libturbojpeg.so" && -s "$B/libasound.so" ]]; then exit 0; fi
rm -f "$B/.ready"
echo "685321cd8700c63a0e4c35b2dbe20084c8d54e37755c110dede70d5ae75e3390  $A" | sha256sum -c -
D=$(mktemp -d)
trap 'rm -rf -- "$D"' EXIT
tar -xzf "$A" -C "$D" --strip-components=1
for p in "$P"/*.patch; do patch -s -d "$D" -p1 --batch --forward < "$p"; done
cp "$U/sdk/lvgl-9.1.cmake" "$D/lv_conf.mk"
(
  cd "$D"
  cat >configure.cmake <<'EOF'
include(lv_conf_default.mk)
include(lv_conf.mk)
configure_file(lv_conf.h.in lv_conf.h)
EOF
  cmake -P configure.cmake
  echo '3b3194b382d7f2023b371d3562bf6905ef76768c3cb6d468296b86b5d9cf127c  lv_conf.h' | sha256sum -c -
  find src demos lvgl.h lv_conf.h -type f -name '*.h' -printf './%p\0' | sort -z >headers
  xargs -0 sha256sum <headers | sha256sum | grep -q '^b09ded22ddf9f479edb65c137e1ef7a0b7b1bd2ffc326b7fc6c0da976ab10ff5 ' || {
    echo "LVGL headers differ from the desktop" >&2; exit 1
  }
  mkdir -p "$B/include/lvgl"
  tar --null -T headers -cf - | tar xf - -C "$B/include/lvgl"
)
python3 "$U/tools/app-links.py" "$C" "$B"
printf '%s\n' "$stamp" >"$B/.ready"
echo "ARM app headers and linker interfaces ready."
