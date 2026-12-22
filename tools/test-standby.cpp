// Host simulation. Exercise the actual state machine, with no hardware access.
#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
using namespace std;
static bool enabled=true,mark=false,netwait=false,asleep=false;
static int64_t clockMs=1000,tickAt=0;
static int wireless=0,page=0,NET=1,rc=0;
static string ssid;
namespace wifi {
    bool disconnectIdle=true,keepAwake=false;
    int64_t lastTraffic=0;
    bool busy(){return netwait;}
    void scan(){}
}
namespace av {bool recording=false,busy=false,active=false,paused=false;}
namespace shop {int job=0;}
namespace browser {int worker=0;}
namespace packages {int worker=0;}
namespace cable {int worker=0;}
namespace runtime {
    struct Client {bool started=true,closing=false,screen=true,run=true,play=false;};
    vector<Client*> slots;
}
bool exists(string path){
    if(path=="/run/glass-wifi-parked")return mark;
    return (path=="/sys/class/net/wlan0"||path=="/var/run/wpa_supplicant/wlan0")&&enabled;
}
string read1(string){return enabled?"0":"1";}
bool manual=false;
bool online(){return enabled&&!manual;}
void render(){}
void write1(string,string){mark=true;}
int64_t nowms(){return clockMs;}
#define fork() 123
#define waitpid(pid,status,flags) (*(status)=::rc,123)
#define unlink(path) (mark=false)
#define execl(...) abort()
#define _exit(code) abort()
#include "../src/standby.inc"
void setScreen(bool off){
    asleep=off;
    standby::screen(off);
    standby::tick(clockMs);
}
void step(int ms){clockMs+=ms;standby::tick(clockMs);}
int main(){
    using namespace standby;
    setScreen(true);step(29500);assert(!wireless);
    step(500);assert(wireless&&mark&&job==Job::Park);
    step(500);assert(!wireless&&owned);
    setScreen(false);assert(wireless&&job==Job::Resume);
    enabled=true;step(500);assert(!wireless&&!owned&&!mark);
    enabled=false;setScreen(true);step(31000);setScreen(false);
    assert(!wireless&&!owned&&!enabled);
    // A manual soft-off leaves both wlan0 and the control socket present.
    enabled=true;manual=true;setScreen(true);step(31000);setScreen(false);
    assert(!wireless&&!owned&&!mark&&string(state())=="off");
    manual=false;setScreen(true);step(31000);step(500);assert(owned);
    manual=true;setScreen(false);assert(!owned&&!wireless&&!mark);
    manual=false;setScreen(true);av::active=true;step(31000);assert(!wireless);
    av::active=false;av::recording=true;step(31000);assert(!wireless);
    av::recording=false;shop::job=1;step(31000);assert(!wireless);
    shop::job=0;runtime::Client client;runtime::slots.push_back(&client);
    step(31000);assert(!wireless);
    runtime::slots.clear();wifi::lastTraffic=clockMs+25000;
    step(30000);assert(!wireless);step(29000);assert(!wireless);
    step(1000);assert(job==Job::Park);
    // Wake while off is still in flight, including a failed resume.
    setScreen(false);assert(job==Job::Resume);
    rc=256;step(500);assert(owned&&!wireless);
    rc=0;step(2000);assert(job==Job::Resume);
    enabled=true;step(500);assert(!owned&&!mark&&!wireless);
    setScreen(true);step(31000);assert(job==Job::Park);
    step(500);enabled=false;setScreen(false);assert(!wireless&&!owned);
    enabled=true;wifi::disconnectIdle=false;setScreen(true);step(35000);assert(!wireless);
    wifi::keepAwake=true;step(35000);assert(!wireless);
    puts("PASS idle timing, manual off, media, recorder, jobs, apps, traffic, wake race, retry, keep-connected");
}
