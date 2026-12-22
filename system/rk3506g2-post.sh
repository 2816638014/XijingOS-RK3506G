#!/bin/sh
set -eu
target=$(realpath "$1")
case "$target" in */buildroot/output/rockchip_hd_rk3506g_evm_nand/target) ;; *) echo "Unexpected target $target"; exit 1 ;; esac
src="$(dirname "$0")/fs-overlay"
install -Dm755 "$src/usr/bin/g2-cpu" "$1/usr/bin/g2-cpu"
install -Dm755 "$src/usr/bin/g2-m0" "$1/usr/bin/g2-m0"
install -Dm755 "$src/usr/bin/g2-m0-keys" "$1/usr/bin/g2-m0-keys"
install -Dm644 "$src/usr/lib/modules/g2_m0_keys.ko" "$1/usr/lib/modules/g2_m0_keys.ko"
install -Dm644 "$src/usr/lib/modules/g2_m0.ko" "$1/usr/lib/modules/g2_m0.ko"
install -Dm644 "$src/usr/lib/modules/g2_cpufreq.ko" "$1/usr/lib/modules/g2_cpufreq.ko"
install -Dm755 "$src/usr/bin/glass-store" "$1/usr/bin/glass-store"
install -Dm755 "$src/usr/bin/glass-files" "$1/usr/bin/glass-files"
for f in publisher.pub sources.txt; do install -Dm644 "$src/usr/lib/glass/$f" "$1/usr/lib/glass/$f"; done
for f in etc/init.d/S03modules_init.sh etc/init.d/S11glassdesk etc/init.d/S36wifibt-init.sh etc/init.d/S55g2-power usr/bin/g2-power usr/bin/g2-wifi etc/network/if-pre-up.d/zz-g2-wifi usr/bin/g2-rgb usr/bin/umtprd usr/bin/glass-factory usr/bin/glass-usb usr/bin/glass-install usr/bin/glass-watch usr/bin/glassdesk usr/lib/libglasslv.so; do
    install -Dm755 "$src/$f" "$1/$f"
done
for f in usr/lib/modules/8821cu.ko usr/lib/glass/gapp.py etc/usbdevice.d/glass.sh etc/usbmount/usbmount.conf etc/asound.conf etc/input-event-daemon.conf.d/g2-volume.conf; do
    install -Dm644 "$src/$f" "$1/$f"
done
for f in "$src"/usr/share/glass/*; do install -Dm644 "$f" "$1/usr/share/glass/$(basename "$f")"; done
for f in pre_init/S10lv_demo S40bluetoothd S99-auto-reboot S99fstrim S99input-event-daemon S99lvgl-test; do
    rm -f "$1/etc/init.d/$f"
done
mkdir -p "$1/usr/share/glass-factory"
cp -a "$src/usr/share/glass-factory/." "$1/usr/share/glass-factory/"

# GlassDesk appliance. Only prune generated Buildroot targets, never a running root.
py="$target/usr/lib/python3.11"
test -d "$py" && test ! -L "$py" && test ! -L "$py/site-packages"
for name in pip pip3 pip3.11 lv_demo rkadk_player_test rkadk_ui_test rkadk_disp_test; do
    rm -f "$target/usr/bin/$name"
done
rm -f "$target/info/System.map-6.1"
rm -rf "$target/usr/share/glass-factory/glass.web"
rm -rf "$target/rockchip-test/npu2" "$py/ensurepip" "$py/turtledemo"
for name in pip pip-23.3.2-py3.11.egg-info setuptools setuptools-69.0.3.dist-info pkg_resources _distutils_hack distutils-precedence.pth; do
    rm -rf "$py/site-packages/$name"
done
chmod 755 "$target/usr/share/glass" "$target/usr/share/glass-factory" "$target/usr/lib/glass"
find "$target/usr/share/glass-factory" -type d -exec chmod 755 {} +
