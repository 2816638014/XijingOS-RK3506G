// SPDX-License-Identifier: GPL-2.0-only
/* 10 Hz monitor for 1S or lab supercapacitor. No forced poweroff on an I/O error. */
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <syslog.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/file.h>
#include <errno.h>
#include <limits.h>
#include "g2-meter.h"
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

/* Older board kernels report the original design minimum. The service
 * owns the runtime trip point. Reject unknown power-source modes. */
static int trip_voltage(int design)
{
    switch (design) {
    case 3400000:
    case CELL_CUTOFF_UV: return CELL_CUTOFF_UV;
    case 3900000: return design;
    default: return 0;
    }
}

struct guard { unsigned backup, low; };
static int decide(struct guard *g, int source, int uv, int ua, int cutoff, int pct)
{
    /* H1 shunt: require real load. With USB present the charger can cycle. */
    bool ok = source == 0 && uv >= 1800000 && uv <= 5500000 &&
              ua <= -20000 && ua > -5000000;
    int debounce = cutoff == CELL_CUTOFF_UV ? 30 : 3;
    /* Use the raw voltage when the model is missing. Brief voltage dips
     * below the reserve floor can still shed load before the 3 s cutoff. */
    bool reserve = ok && (cutoff == 3900000 ||
        (pct<0 ? uv<=3550000 : (uv<=3450000 || (pct<=10 && uv<=3550000))));
    g->backup = reserve ? (g->backup < 3 ? g->backup + 1 : 3) : 0;
    g->low = ok && uv <= cutoff ? (g->low < (unsigned)debounce ? g->low + 1 : (unsigned)debounce) : 0;
    return g->low >= (unsigned)debounce ? 2 : g->backup >= 3 ? 1 : 0;
}

static int test(void)
{
    struct guard g = {0};
    /* Exercise the same decision functions used by the monitor. */
#define STEP(v,a,limit) decide(&g, supply(v,a),v,a,limit,-1)
    if (trip_voltage(3400000) != CELL_CUTOFF_UV ||
        trip_voltage(CELL_CUTOFF_UV) != CELL_CUTOFF_UV ||
        trip_voltage(3900000) != 3900000 || trip_voltage(0)) return 1;
    for (int i=0; i<60; i++) {
        if (STEP(3200000, 450000, CELL_CUTOFF_UV)) return 1;
        if (STEP(3300000, 0, CELL_CUTOFF_UV)) return 1;
        if (STEP(0, -400000, CELL_CUTOFF_UV)) return 1;
        if (STEP(3940000, -250000, CELL_CUTOFF_UV)) return 1;
    }
    for (int i=0; i<40; i++)
        if (STEP(CELL_CUTOFF_UV+1,-250000,CELL_CUTOFF_UV) == 2) return 1;
    for (int i=0; i<29; i++)
        if (STEP(3300000,-250000,CELL_CUTOFF_UV) == 2) return 1;
    if (STEP(3300000,150000,CELL_CUTOFF_UV)) return 1;
    for (int i=0; i<30; i++)
        if (STEP(CELL_CUTOFF_UV,-250000,CELL_CUTOFF_UV) != (i<2 ? 0 : i<29 ? 1 : 2)) return 1;
    if (STEP(3380000,100000,CELL_CUTOFF_UV)) return 1;
    g=(struct guard){0};
    for(int j=0;j<100;j++)if(decide(&g,0,3550000,-300000,CELL_CUTOFF_UV,35))return 1;
    for(int j=0;j<3;j++)if(decide(&g,0,3480000,-300000,CELL_CUTOFF_UV,10)!=(j==2))return 1;
    g=(struct guard){0};
    for(int j=0;j<3;j++)if(decide(&g,0,3440000,-300000,CELL_CUTOFF_UV,50)!=(j==2))return 1;
    for(int j=0;j<30;j++)if(decide(&g,0,CELL_CUTOFF_UV-10000,-300000,CELL_CUTOFF_UV,80)!=(j==29?2:1))return 1;
    g=(struct guard){0};
    puts("PASS reserve: calibrated threshold, raw override, independent cutoff");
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
        if(!strcmp(mode,"disconnect")||!strcmp(mode,"reconnect")){
            int fd=open("/dev/null",O_WRONLY);
            if(fd>=0){dup2(fd,1);dup2(fd,2);}
            execl("/usr/sbin/wpa_cli","wpa_cli","-i","wlan0",mode,(char*)0);
        }else execl("/usr/bin/g2-wifi", "g2-wifi", mode, (char *)0);
        _exit(127);
    }
}

static volatile sig_atomic_t stopping;
static void stop_guard(int signum){(void)signum;stopping=1;}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--test")) return test();
    if (argc != 1) return 2;
    int lock = open("/run/g2-power.lock", O_WRONLY|O_CREAT|O_CLOEXEC, 0600);
    if (lock < 0 || flock(lock, LOCK_EX|LOCK_NB)) return 1;
    struct guard g = {0};
    struct meter meter={0};
    unlink(SNAPSHOT);
    int cutoff = 0, old_bl = -1, saved_wifi = 0, plugged = 0;
    struct gauge_attr limit = { CAP "voltage_min_design", -1 };
    struct gauge_attr voltage = { CAP "voltage_now", -1 };
    struct gauge_attr current = { CAP "current_now", -1 };
    bool saving = false;
    openlog("g2-power", LOG_PID, LOG_DAEMON);
    struct sigaction sa={.sa_handler=stop_guard};
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM,&sa,NULL);
    while (!stopping) {
        usleep(100000);
        pid_t finished;
        while ((finished=waitpid(-1, NULL, WNOHANG)) > 0)
            if(finished==meter.writer)meter.writer=0;
#ifdef G2_GAUGE_COMPARE
        /* Test binary only. Switch readers without restarting protection
         * or resetting the debounce counters during a battery run. */
        bool legacy = access("/run/g2-compare-old", F_OK) == 0;
#else
        const bool legacy = false;
#endif
        int invalid = legacy ? (access(CAP "status", R_OK) || number(limit.path, &cutoff))
                             : sample(&limit, &cutoff);
        cutoff = invalid ? 0 : trip_voltage(cutoff);
        if (!cutoff) {
            meter.last=-1;meter.tail=meter.low=0;g = (struct guard){0}; cutoff = 0; sleep(1); continue;
        }
        int uv = 0, ua = 0;
        if (legacy ? (number(voltage.path, &uv) || number(current.path, &ua))
                   : (sample(&voltage, &uv) || sample(&current, &ua)))
            uv = 0;
        int source = supply(uv, ua);
        int64_t now=meter_ms();
        int pct=-1;
        if(cutoff==CELL_CUTOFF_UV && meter_valid(uv,ua)){
            if(!meter.initialized)meter_restore(&meter,now,uv,ua);
            meter_tick(&meter,now,uv,ua);
            pct=meter.pct;
        }else{
            meter.last=-1;meter.tail=meter.low=0;
            if(cutoff!=CELL_CUTOFF_UV && meter.initialized){
                meter=(struct meter){0};
                unlink(SNAPSHOT);
            }
        }
        int state = decide(&g, source, uv, ua, cutoff, pct);
        plugged = source == 1 ? (plugged < 5 ? plugged + 1 : 5) : 0;
        if (state && !saving) {
            int disabled = 1;
            saving = true;
            saved_wifi = !number(WLAN, &disabled) && !disabled;
            if (!number(BL, &old_bl) && old_bl > 25) put(BL, "25");
            if(saved_wifi && cutoff==CELL_CUTOFF_UV){
                /* A hard unbind increased measured consumption on RTL8811CU.
                 * Only resume a link we actually parked ourselves. */
                int carrier=0;
                saved_wifi=(!number("/sys/class/net/wlan0/carrier",&carrier) && carrier &&
                            access("/run/glass-wifi-parked",F_OK)) ? 2 : 0;
            }
            if (saved_wifi) wifi(saved_wifi==2?"disconnect":"off");
            syslog(LOG_NOTICE, "backup %d uV %d uA", uv, ua);
        }
        if (saving && (plugged == 5 || (source == 0 && cutoff == CELL_CUTOFF_UV && uv > 3700000 && uv < 4400000))) {
            int current_bl=-1;
            if (old_bl > 25 && !number(BL,&current_bl) && current_bl==25) {
                char text[32]; snprintf(text, sizeof(text), "%d", old_bl); put(BL, text);
            }
            int disabled=1;
            if(saved_wifi==1)wifi("on");
            if(saved_wifi==2 && !number(WLAN,&disabled) && !disabled &&
               access("/run/glass-wifi-parked",F_OK))wifi("reconnect");
            old_bl=-1;saved_wifi=0;
            saving = false;
            syslog(LOG_NOTICE, "external supply restored");
        }
        if(pct>=0)meter_output(&meter,now,saving,false);
        if (state == 2 && !number(CAP "voltage_now", &uv) &&
            !number(CAP "current_now", &ua) && uv <= cutoff && supply(uv, ua) == 0) {
            put(BL, "0");
            syslog(LOG_CRIT, "H1 low: %d uV %d uA, orderly poweroff", uv, ua);
            dprintf(STDERR_FILENO, "g2-power: shutdown %d uV %d uA\n", uv, ua);
            put("/run/g2-low", "1");
            if(pct>=0)meter_output(&meter,now,saving,true);
            sync();
            execl("/usr/sbin/poweroff", "poweroff", (char *)0);
            syslog(LOG_ERR, "exec poweroff: %s", strerror(errno));
            sleep(1);
        }
    }
    if(cutoff==CELL_CUTOFF_UV)meter_flush(&meter,access("/run/g2-low",F_OK)==0);
    return 0;
}
