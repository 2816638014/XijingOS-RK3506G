// SPDX-License-Identifier: GPL-2.0-only
/* 10 Hz monitor for 1S or lab supercapacitor. No forced poweroff on an I/O error. */
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <syslog.h>
#include <sys/wait.h>
#include <sys/file.h>
#include <errno.h>
#include <limits.h>
#define CAP "/sys/class/power_supply/g2-storage/"
#define WLAN "/sys/devices/platform/g2-controls/wlan_disable"
#define BL "/sys/class/backlight/backlight/brightness"

static int number(const char *path, int *result)
{
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    int n = fscanf(f, "%d", result);
    fclose(f);
    return n == 1 ? 0 : -1;
}

/* Reuse the handles only. Offset zero asks sysfs for a new reading each
 * time. A failed read invalidates this handle and never returns old data. */
struct gauge_attr { const char *path; int fd; };
static int sample(struct gauge_attr *attr, int *result)
{
    char buf[32], *end;
    ssize_t n;
    if (attr->fd < 0)
        attr->fd = open(attr->path, O_RDONLY | O_CLOEXEC);
    if (attr->fd < 0) return -1;
    do {
        n = pread(attr->fd, buf, sizeof(buf) - 1, 0);
    } while (n < 0 && errno == EINTR);
    if (n > 1 && n < (ssize_t)sizeof(buf) - 1 && buf[n - 1] == '\n') {
        buf[n - 1] = 0;
        errno = 0;
        long value = strtol(buf, &end, 10);
        if (!errno && end == buf + n - 1 && value >= INT_MIN && value <= INT_MAX) {
            *result = (int)value;
            return 0;
        }
    }
    close(attr->fd);
    attr->fd = -1;
    return -1;
}

static void put(const char *path, const char *s)
{
    FILE *f = fopen(path, "w");
    if (f) { fprintf(f, "%s\n", s); fclose(f); }
}

/* The PHY's USB and SDP flags stay high on this board after unplug.
 * The verified H1 shunt, not the OTG state, determines the direction.
 */
static int supply(int uv, int ua)
{
    if (uv < 1800000 || uv > 5500000 || ua <= -5000000 || ua >= 5000000)
        return -1;
    if (ua <= -20000) return 0;
    if (ua >= 20000 || uv >= 4100000) return 1;
    return -1;
}

struct guard { unsigned backup, low; };
static int decide(struct guard *g, int source, int uv, int ua, int cutoff)
{
    /* H1 shunt: require real load. With USB present the charger can cycle. */
    bool ok = source == 0 && uv >= 1800000 && uv <= 5500000 &&
              ua <= -20000 && ua > -5000000;
    int debounce = cutoff == 3400000 ? 30 : 3;
    bool reserve = ok && (cutoff == 3900000 || uv <= 3550000);
    g->backup = reserve ? (g->backup < 3 ? g->backup + 1 : 3) : 0;
    g->low = ok && uv <= cutoff ? (g->low < (unsigned)debounce ? g->low + 1 : (unsigned)debounce) : 0;
    return g->low >= (unsigned)debounce ? 2 : g->backup >= 3 ? 1 : 0;
}

static int test(void)
{
    struct guard g = {0};
    /* Exercise the same decision functions used by the monitor. */
#define STEP(v,a,limit) decide(&g, supply(v,a),v,a,limit)
    for (int i=0; i<60; i++) {
        if (STEP(3200000, 450000, 3400000)) return 1;
        if (STEP(3300000, 0, 3400000)) return 1;
        if (STEP(0, -400000, 3400000)) return 1;
        if (STEP(3940000, -250000, 3400000)) return 1;
    }
    for (int i=0; i<29; i++)
        if (STEP(3300000,-250000,3400000) == 2) return 1;
    if (STEP(3380000,150000,3400000)) return 1;
    for (int i=0; i<30; i++)
        if (STEP(3399000,-250000,3400000) != (i<2 ? 0 : i<29 ? 1 : 2)) return 1;
    if (STEP(3380000,100000,3400000)) return 1;
    puts("PASS 1S: charge inhibit, idle, bad reading, discharge, transient, 3s low, restore");
    for (int i=0; i<3; i++)
        if (STEP(4100000,-250000,3900000) != (i<2 ? 0 : 1)) return 1;
    for (int i=0; i<3; i++)
        if (STEP(3899000,-250000,3900000) != (i<2 ? 1 : 2)) return 1;
    if (STEP(3910000,150000,3900000)) return 1;
    puts("PASS 2.5F: load shedding, 0.3s low, restore");
    return 0;
}

static void wifi(const char *mode)
{
    if (fork() == 0) {
        execl("/usr/bin/g2-wifi", "g2-wifi", mode, (char *)0);
        _exit(127);
    }
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--test")) return test();
    if (argc != 1) return 2;
    int lock = open("/run/g2-power.lock", O_WRONLY|O_CREAT|O_CLOEXEC, 0600);
    if (lock < 0 || flock(lock, LOCK_EX|LOCK_NB)) return 1;
    struct guard g = {0};
    int cutoff = 0, old_bl = -1, saved_wifi = 0, plugged = 0;
    struct gauge_attr limit = { CAP "voltage_min_design", -1 };
    struct gauge_attr voltage = { CAP "voltage_now", -1 };
    struct gauge_attr current = { CAP "current_now", -1 };
    bool saving = false;
    openlog("g2-power", LOG_PID, LOG_DAEMON);
    for (;;) {
        usleep(100000);
        while (waitpid(-1, NULL, WNOHANG) > 0) {}
#ifdef G2_GAUGE_COMPARE
        /* Test binary only. Switch readers without restarting protection
         * or resetting the debounce counters during a battery run. */
        bool legacy = access("/run/g2-compare-old", F_OK) == 0;
#else
        const bool legacy = false;
#endif
        int invalid = legacy ? (access(CAP "status", R_OK) || number(limit.path, &cutoff))
                             : sample(&limit, &cutoff);
        if (invalid || (cutoff != 3400000 && cutoff != 3900000)) {
            g = (struct guard){0}; cutoff = 0; sleep(1); continue;
        }
        int uv = 0, ua = 0;
        if (legacy ? (number(voltage.path, &uv) || number(current.path, &ua))
                   : (sample(&voltage, &uv) || sample(&current, &ua)))
            uv = 0;
        int source = supply(uv, ua);
        int state = decide(&g, source, uv, ua, cutoff);
        plugged = source == 1 ? (plugged < 5 ? plugged + 1 : 5) : 0;
        if (state && !saving) {
            int disabled = 1;
            saving = true;
            saved_wifi = !number(WLAN, &disabled) && !disabled;
            if (!number(BL, &old_bl) && old_bl > 25) put(BL, "25");
            if (saved_wifi) wifi("off");
            syslog(LOG_NOTICE, "backup %d uV %d uA", uv, ua);
        }
        if (saving && (plugged == 5 || (source == 0 && cutoff == 3400000 && uv > 3700000 && uv < 4400000))) {
            if (old_bl > 25) {
                char text[32]; snprintf(text, sizeof(text), "%d", old_bl); put(BL, text);
            }
            if (saved_wifi) wifi("on");
            saving = false;
            syslog(LOG_NOTICE, "external supply restored");
        }
        if (state == 2 && !number(CAP "voltage_now", &uv) &&
            !number(CAP "current_now", &ua) && uv <= cutoff && supply(uv, ua) == 0) {
            put(BL, "0");
            syslog(LOG_CRIT, "H1 low: %d uV %d uA, orderly poweroff", uv, ua);
            dprintf(STDERR_FILENO, "g2-power: shutdown %d uV %d uA\n", uv, ua);
            put("/run/g2-low", "1");
            sync();
            execl("/usr/sbin/poweroff", "poweroff", (char *)0);
            syslog(LOG_ERR, "exec poweroff: %s", strerror(errno));
            sleep(1);
        }
    }
}
