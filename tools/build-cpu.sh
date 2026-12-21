#!/bin/bash
set -eu
U=$(cd "$(dirname "$0")/.." && pwd)
D="$PWD/output/g2-glass/cpu"
C="$PWD/prebuilts/gcc/linux-x86/arm/gcc-arm-10.3-2021.07-x86_64-arm-none-linux-gnueabihf/bin/arm-none-linux-gnueabihf-"
test -f kernel/Module.symvers
mkdir -p "$D" "$U/build"
cp "$U/system/cpu/g2_cpufreq.c" "$D/"
echo 'obj-m := g2_cpufreq.o' > "$D/Makefile"
make -C kernel ARCH=arm CROSS_COMPILE="$C" M="$D" modules
"${C}strip" --strip-debug -o "$U/build/g2_cpufreq.ko" "$D/g2_cpufreq.ko"
modinfo -F vermagic "$U/build/g2_cpufreq.ko"
buildroot/output/latest/host/bin/arm-linux-gcc -Os -s -Wall -Wextra "$U/system/g2-power.c" -o "$U/build/g2-power"
