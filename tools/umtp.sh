#!/bin/bash
set -eu
U=$(cd "$(dirname "$0")/.." && pwd)
F=$PWD/output/g2-glass
H=$(realpath buildroot/output/latest/host/bin)
mkdir -p "$F/umtp" "$U/build"
tar -xzf "$U/vendor/umtp.tar.gz" -C "$F/umtp" --strip-components=1
cd "$F/umtp"
echo '8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903  LICENSE'|sha256sum -c -
sed -i 's|/etc/umtprd/umtprd.conf|/run/glass-mtp.conf|' inc/default_cfg.h
make -B -j8 CC="$H/arm-linux-gcc"
cp umtprd "$U/build/umtprd"
cp LICENSE "$U/vendor/uMTP-LICENSE"
