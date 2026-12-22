/* Host or target: no writes to sysfs and no shutdown operations. */
#define main monitor_main
#include "../system/g2-power.c"
#undef main
#include <assert.h>

static void replace(int fd, const char *s)
{
    assert(ftruncate(fd, 0) == 0);
    assert(pwrite(fd, s, strlen(s), 0) == (ssize_t)strlen(s));
}
static void test_meter(void)
{
    struct meter m;
    meter_begin(&m, 0, 3700000, 360000, -1, 0);
    double start = m.q;
    for (int j = 1; j <= 100; ++j)
        meter_tick(&m, j * 100, 3700000, 360000);
    assert(m.q == start + 1000);
    meter_tick(&m, 20000, 3700000, 360000);
    assert(m.q == start + 1000);
    assert(!meter_valid(0, 0));
    meter_begin(&m, 0, 4180000, 0, -1, 0);
    for (int j = 1; j <= 59; ++j)
        meter_tick(&m, j * 1000, 4180000, 0);
    assert(!m.full && m.pct == 99);
    meter_tick(&m, 60000, 4180000, 0);
    assert(m.full && m.pct == 100);
    meter_tick(&m, 61000, 4110000, -250000);
    assert(!m.full);
    meter_begin(&m, 0, 3400000, -200000, -1, 0);
    for (int j = 1; j <= 5; ++j)
        meter_tick(&m, j * 1000, 3400000, -200000);
    assert(m.pct > 2);
    puts("PASS: integration, missed samples, full confirmation and low warning");
}

int main(void)
{
    char file[] = "/tmp/g2-test-pread-XXXXXX";
    int fd = mkstemp(file), value = 0;
    assert(fd >= 0);
    struct gauge_attr a = {file, -1};
    replace(fd, "4100000\n");
    assert(!sample(&a, &value) && value == 4100000);
    int kept = a.fd;
    assert(fcntl(kept, F_GETFD) & FD_CLOEXEC);
    replace(fd, "-70080\n");
    assert(!sample(&a, &value) && a.fd == kept && value == -70080);
    const char *bad[] = {"", "1", "1x\n", "9999999999\n", "-\n", "\n"};
    for (unsigned i = 0; i < sizeof(bad)/sizeof(bad[0]); ++i) {
        replace(fd, bad[i]);
        assert(sample(&a, &value) < 0 && a.fd == -1);
    }
    replace(fd, "0\n");
    assert(!sample(&a, &value) && value == 0);
    close(fd);
    close(a.fd);
    a.fd = -1;
    assert(unlink(file) == 0);
    assert(sample(&a, &value) < 0);
    puts("PASS: refreshed, signed, invalid, overflow, reopen, missing, close-on-exec");
    test_meter();
    return test();
}
