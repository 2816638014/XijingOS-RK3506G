#pragma once
#include <sys/file.h>
namespace rkcloud {
// System traffic policy accepts an advisory keep-awake lease during RTC.
// Kernel automatically releases it if the desktop dies.
class WifiLatency {
    int fd=-1;
public:
    void start(){
        if(fd>=0)return;
        fd=open("/run/glass-net-live",O_WRONLY|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600);
        if(fd>=0&&flock(fd,LOCK_EX|LOCK_NB)){close(fd);fd=-1;}
    }
    void stop(){if(fd>=0)close(fd);fd=-1;}
    ~WifiLatency(){stop();}
};
}
