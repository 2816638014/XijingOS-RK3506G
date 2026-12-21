#!/usr/bin/env python3
"""One supervised, battery-only comparison. Leaves native keys enabled."""
import os
import time

base = "/sys/class/power_supply/g2-storage/"
cpu = "/sys/devices/system/cpu/"
scan = "/sys/bus/platform/devices/ff4e8000.adc/scan"
screen = "/sys/class/backlight/backlight/bl_power"
clock = time.monotonic


def read(path):
    with open(path) as f:
        return f.readline().strip()


def irq_count(tag):
    with open("/proc/interrupts") as f:
        for line in f:
            if tag in line:
                return sum(int(x) for x in line.split(":")[1].split("GIC")[0].split())
    return -1


def main():
    if not read(scan).startswith("valid=1 ") or read(screen) != "0":
        raise SystemExit("Start with the screen on and M0 keys in service")
    print("waiting", flush=True)
    end = clock() + 180
    while clock() < end:
        if read(screen) == "4" and int(read(base+"current_now")) <= -20000:
            break
        time.sleep(.5)
    else:
        raise SystemExit("No screen-off battery run")
    start = clock()
    print("started", flush=True)
    with open("/run/m0-key-power.csv", "w", buffering=1) as out:
        print("seconds,keys,bl_power,cpu,khz,uv,ua,irq,busy_ticks,total_ticks,rx,tx", file=out)
        for i in range(68):
            time.sleep(max(0, start+i-clock()))
            if i == 34:
                if read(screen) != "4" or " keys=0 " not in read(scan):
                    raise SystemExit("Screen on or key down")
                if os.system("/usr/bin/g2-m0-keys off") != 0:
                    raise SystemExit("Rebind failed")
            m0 = os.path.exists(scan)
            irq = irq_count("g2-m0-buttons" if m0 else "ff4e8000.adc")
            t = list(map(int, read("/proc/stat").split()[1:9]))
            net = "/sys/class/net/wlan0/statistics/"
            stats = [read(net+k+"_bytes") if os.path.exists(net+k+"_bytes") else -1
                     for k in ["rx", "tx"]]
            print(round(clock()-start, 3), "M0" if m0 else "Linux", read(screen),
                  read(cpu+"online"), read(cpu+"cpufreq/policy0/scaling_cur_freq"),
                  read(base+"voltage_now"), read(base+"current_now"), irq,
                  sum(t)-t[3]-t[4], sum(t), *stats, sep=",", file=out)
    print("done", flush=True)


if __name__ == "__main__":
    main()
