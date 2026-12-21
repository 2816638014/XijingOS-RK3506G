#!/bin/sh
# E103-RTL8811CU only needs cfg80211; modprobe resolves rfkill.
case "$1" in
 start|restart) modprobe cfg80211 ;;
 stop) : ;;
esac
