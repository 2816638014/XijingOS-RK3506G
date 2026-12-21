# Sourced by the vendor usbdevice script for start and udev update.
USB_PRODUCT="GlassDesk"
case "$(cat /run/glass-usb.mode 2>/dev/null || :)" in
 dual) USB_FUNCS="mtp adb";;
 mtp) USB_FUNCS="mtp";;
 *) USB_FUNCS="adb";;
esac
