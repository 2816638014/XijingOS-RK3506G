#!/bin/bash
# Local app build only. Never copy this link library to a device.
set -euo pipefail
export LC_ALL=C
U=$(cd "$(dirname "$0")/.." && pwd)
: "${G2_SDK:?Set G2_SDK to the extracted vendor SDK or the minimal source directory}"
H=$(realpath "${G2_HOST:-$HOME/arm-buildroot-linux-gnueabihf_sdk-buildroot}")
C="$H/bin/arm-linux-gcc"
[[ $("$C" -dumpmachine) == arm-buildroot-linux-gnueabihf ]]
S=$("$C" -print-sysroot)
G2_SDK=$(realpath "$G2_SDK")
A="$G2_SDK/buildroot/dl/lvgl/lvgl-9.1.tar.gz"
P="$G2_SDK/buildroot/package/lvgl/lvgl/9.1"
echo "685321cd8700c63a0e4c35b2dbe20084c8d54e37755c110dede70d5ae75e3390  $A" | sha256sum -c -
patches=("$P"/*.patch)
[[ ${#patches[@]} == 23 ]] || { echo 'Expected the 23 vendor patches for LVGL 9.1' >&2; exit 1; }
D=$(mktemp -d)
trap 'rm -rf -- "$D"' EXIT
PNG="$G2_SDK/buildroot/dl/libpng/libpng-1.6.42.tar.xz"
echo "c919dbc11f4c03b05aba3f8884d8eb7adfe3572ad228af972bb60057bdb48450  $PNG" | sha256sum -c -
tar -xJf "$PNG" -C "$D"
cmake -S "$D/libpng-1.6.42" -B "$D/png" -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm \
  -DCMAKE_C_COMPILER="$C" -DCMAKE_SYSROOT="$S" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DPNG_SHARED=OFF -DPNG_TESTS=OFF -DPNG_TOOLS=OFF
cmake --build "$D/png" --target png_static -j "${JOBS:-4}"
tar -xzf "$A" -C "$D" --strip-components=1
for p in "${patches[@]}"; do patch -s -d "$D" -p1 --batch --forward < "$p"; done
cp "$U/sdk/lvgl-9.1.cmake" "$D/lv_conf.mk"

cat >> "$D/CMakeLists.txt" <<'EOF'

# The desktop supplies its own display backend.
set_source_files_properties(src/drivers/display/rkadk/rkadk.c PROPERTIES HEADER_FILE_ONLY ON)
set_target_properties(lvgl PROPERTIES OUTPUT_NAME glasslv NO_SONAME ON)
target_link_options(lvgl PRIVATE -Wl,-soname,libglasslv.so,-z,defs,-z,noexecstack)
target_include_directories(lvgl PRIVATE "${CMAKE_SOURCE_DIR}/libpng-1.6.42" "${CMAKE_SOURCE_DIR}/png")
target_link_options(lvgl PRIVATE -Wl,--exclude-libs,libpng16.a)
target_link_libraries(lvgl PRIVATE freetype "${CMAKE_SOURCE_DIR}/png/libpng16.a" z m pthread)
EOF
cmake -S "$D" -B "$D/out" -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm \
  -DCMAKE_C_COMPILER="$C" -DCMAKE_CXX_COMPILER="$H/bin/arm-linux-g++" \
  -DCMAKE_ASM_COMPILER="$C" -DCMAKE_SYSROOT="$S" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS="-ffile-prefix-map=$D=/usr/src/lvgl" -DBUILD_SHARED_LIBS=ON \
  -DLV_CONF_BUILD_DISABLE_THORVG_INTERNAL=ON -DLV_CONF_BUILD_DISABLE_EXAMPLES=ON
echo "3b3194b382d7f2023b371d3562bf6905ef76768c3cb6d468296b86b5d9cf127c  $D/lv_conf.h" | sha256sum -c -
cmake --build "$D/out" --target lvgl -j "${JOBS:-4}"
"$H/bin/arm-linux-strip" "$D/out/lib/libglasslv.so"
(cd "$D" && find src demos lvgl.h lv_conf.h -type f -name '*.h' -printf './%p\0' | sort -z | xargs -0 sha256sum | sha256sum | grep -q '^b09ded22ddf9f479edb65c137e1ef7a0b7b1bd2ffc326b7fc6c0da976ab10ff5 ') || {
  echo "Headers differ from the reference BSP" >&2; exit 1
}
"$H/bin/arm-linux-nm" -D --defined-only "$D/out/lib/libglasslv.so" | awk '{print $2,$3}' | sort | sha256sum | grep -q '^c4318353e42c0989e1e76bcb7d4462862c8717a02549d1562e7e245b8645fd00 ' || {
  echo "LVGL exports differ from the reference BSP" >&2; exit 1
}
# Keep the app-only library separate from the BSP runtime.
B="$U/build/app-sdk"
mkdir -p "$B/include/lvgl"
(cd "$D" && find src demos lvgl.h lv_conf.h -type f -name '*.h' -print0 | tar --null -T - -cf -) | tar xf - -C "$B/include/lvgl"
cp "$D/out/lib/libglasslv.so" "$B/libglasslv.so"
echo "Ready: export G2_APP_SDK=\"$B\""
