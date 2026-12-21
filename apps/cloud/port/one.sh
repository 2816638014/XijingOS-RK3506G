#!/bin/bash
set -eu
out="$D/obj/$(basename "$1").o"
if [ -s "$out" ] && [ "$out" -nt "$1" ];then exit;fi
"$H/arm-linux-g++" -std=gnu++20 -Os -fPIC -fno-gnu-unique -fvisibility=hidden -ffunction-sections -fdata-sections -Wno-psabi -D_FILE_OFFSET_BITS=64 -I"$Y/app/src" -I"$D/inc" -I"$D/inc/include" -I"$Y/extern/libpeer/src" -I"$Y/extern/libpeer/third_party/mbedtls/include" -I"$D/dist/include" -I"$F/ff/include" -I"$D/inc/include/borealis/extern/tinyxml2" -c "$1" -o "$out" >"$out.log" 2>&1 || { echo "$1";grep -m2 -E 'error:|fatal error' "$out.log" |cut -c1-200;exit 1; }
