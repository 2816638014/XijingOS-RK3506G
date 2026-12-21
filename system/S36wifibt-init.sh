#!/bin/sh
# The E103-RTL8811CU has no Bluetooth controller.
case "$1" in
 start|restart)
   if [ "$(wifibt-util.sh chip)" = RTL8811CU ]; then
     exec /usr/bin/wifibt-init.sh start_wifi
   fi
   ;;
 stop) ;;
 *) exit 3 ;;
esac
exec /usr/bin/wifibt-init.sh "$1"
