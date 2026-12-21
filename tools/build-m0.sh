#!/bin/bash
# SDK root, same Linux build as the board. No flashing or auto-load.
set -eu
U=$(cd "$(dirname "$0")/.." && pwd)
D="$PWD/output/g2-glass/m0"
C="$PWD/prebuilts/gcc/linux-x86/arm/gcc-arm-10.3-2021.07-x86_64-arm-none-linux-gnueabihf/bin/arm-none-linux-gnueabihf-"
T="$PWD/prebuilts/gcc/linux-x86/arm/gcc-arm-none-eabi-10-2020-q4-major-x86_64-linux/bin/arm-none-eabi-"
test -f kernel/Module.symvers
mkdir -p "$D" "$U/build"
cp "$U"/system/m0/{clock.c,gauge.h,keys.h,alert.h,m0.ld,g2_m0.c,g2_m0_keys.c} "$D/"
(
 cd "$D"
 "${T}gcc" -Os -Wall -Wextra -Werror -ffreestanding -fno-builtin -nostdlib -mthumb -mcpu=cortex-m0 -Wl,-Tm0.ld -o m0.elf clock.c
 "${T}objcopy" -O binary m0.elf m0.bin
 "${T}size" m0.elf
 python3 -c 'import pathlib
b=pathlib.Path("m0.bin").read_bytes()
assert 192<len(b)<=2048 and int.from_bytes(b[:4],"little")==4096
assert all(192<=v<len(b) and v%2 for v in [int.from_bytes(b[i:i+4],"little") for i in range(4,192,4)])
pathlib.Path("m0_blob.h").write_text("static const unsigned char fw[]={"+",".join(map(str,b))+"};\n")'
 echo "obj-m := g2_m0.o g2_m0_keys.o" > Makefile
)
make -C kernel ARCH=arm CROSS_COMPILE="$C" M="$D" modules
"${C}strip" --strip-debug -o "$U/build/g2_m0.ko" "$D/g2_m0.ko"
"${C}strip" --strip-debug -o "$U/build/g2_m0_keys.ko" "$D/g2_m0_keys.ko"
cp "$D/m0.bin" "$U/build/g2-m0-clock.bin"
modinfo -F vermagic "$U/build/g2_m0.ko"
