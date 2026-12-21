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
    return test();
}
