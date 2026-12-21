// Share the existing desktop loop with input, power telemetry and networking.
// Keep the driver bound so the 8811CU can enter its unassociated idle mode.
// Write the marker first so a restarted desktop can restore the connection.
namespace standby {
constexpr auto marker="/run/glass-wifi-parked";
constexpr int grace=30000;
enum class Job { Manual, Park, Resume };
Job job=Job::Manual;
bool owned=exists(marker),background=false;
int64_t sleepAt=0,quietFrom=0,nextCheck=0,retry=0;
int failures=0;
bool work(){
    if(av::recording||av::busy||(av::active&&!av::paused)||shop::job>0||
       browser::worker>0||packages::worker>0||cable::worker>0||wifi::busy())return true;
    // A retained player with no ongoing stream has no work to protect.
    for(auto &c:runtime::slots)
        if(c&&c->started&&!c->closing&&c->screen&&(c->run||!c->play))return true;
    return false;
}
void forget(){
    owned=false;unlink(marker);failures=0;job=Job::Manual;retry=0;
}
void screen(bool off){
    sleepAt=quietFrom=off?nowms():0;nextCheck=retry=0;failures=0;background=false;
}
void launch(Job op,int64_t t){
    const bool park=op==Job::Park;
    if(park){
        write1(marker,"1");
        if(!exists(marker)){retry=t+grace;return;}
        owned=true;
    }
    wireless=fork();
    if(!wireless){
        if(park)execl("/usr/sbin/wpa_cli","wpa_cli","-i","wlan0","disconnect",nullptr);
        else execl("/usr/bin/g2-wifi","g2-wifi","on",nullptr);
        _exit(127);
    }
    if(wireless<0){
        if(park)forget();
        retry=t+5000;return;
    }
    job=op;ssid.clear();tickAt=0;
    fprintf(stderr,"standby wifi %s t=%lld\n",park?"park":"resume",(long long)t);
}
void tick(int64_t t){
    if(wireless>0){
        int rc=0;
        auto result=waitpid(wireless,&rc,WNOHANG);
        if(!result||(result<0&&errno==EINTR))return;
        wireless=0;tickAt=nextCheck=0;
        bool ok=result>0&&rc==0;
        if(job!=Job::Manual)fprintf(stderr,"standby wifi result=%d t=%lld\n",rc,(long long)t);
        if(job==Job::Park){
            if(!ok){
                failures=1;quietFrom=t;retry=t;
            }
        }else if(job==Job::Resume){
            if(ok&&online()&&exists("/sys/class/net/wlan0"))forget();
            else {++failures;retry=t+min(30000,1500*min(20,failures));}
        }
        job=Job::Manual;
        if(!asleep&&page==NET){if(online())wifi::scan();render();}
    }
    if((!asleep&&!owned)||t<nextCheck)return;
    nextCheck=t+400;
    background=asleep&&work();
    bool protect=background||!wifi::disconnectIdle||wifi::keepAwake;
    if(protect||wifi::lastTraffic>quietFrom)quietFrom=t;
    if(t<retry||exists("/run/g2-low"))return;
    if(owned){
        if(!online()){forget();return;}
        if(!asleep||protect||failures)launch(Job::Resume,t);
        return;
    }
    if(!asleep||protect||!quietFrom||t-quietFrom<grace)return;
    if(read1("/sys/devices/platform/g2-controls/wlan_disable")!="0"||
       !exists("/sys/class/net/wlan0")||!exists("/var/run/wpa_supplicant/wlan0"))return;
    launch(Job::Park,t);
}
const char *state(){
    if(wireless>0)return "switching";
    if(!online())return "off";
    if(owned&&read1("/sys/class/net/wlan0/operstate")!="up")return "parked";
    return read1("/sys/class/net/wlan0/operstate")=="up"?"linked":"connecting";
}
}
