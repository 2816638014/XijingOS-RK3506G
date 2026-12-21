#!/bin/bash
set -eu
U=$(cd "$(dirname "$0")"/.. && pwd)
F=$PWD/output/g2-glass
L=$(realpath buildroot/output/latest)
export PATH=$L/host/bin:/usr/bin:/bin
mkdir -p "$F/dav"
tar xf "$U/vendor/dav1d.tar.gz" -C "$F/dav" --strip-components=1
meson setup "$F/dav-build" "$F/dav" --prefix="$F/dav-out" --libdir=lib --cross-file "$L/host/etc/meson/cross-compilation.conf" -Ddefault_library=static -Dbuildtype=release -Denable_tests=false -Denable_tools=true -Dbitdepths=8 -Dxxhash_muxer=disabled
ninja -C "$F/dav-build" -j10 install
cp "$F/dav/COPYING" "$U/vendor/dav1d-COPYING"
