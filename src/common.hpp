#pragma once
#include <lvgl.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <mutex>
#include <atomic>
#include <thread>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
using namespace std;
constexpr int W=480,H=854;
constexpr auto SHARE="/usr/share/glass/";
constexpr auto APPS="/userdata/GlassApps";
constexpr auto TF="/mnt/sdcard";
inline int64_t nowms(){return chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();}
inline string read1(const string&p){char s[512]={};FILE*f=fopen(p.c_str(),"r");if(f){fgets(s,sizeof(s),f);fclose(f);}s[strcspn(s,"\r\n")]=0;return s;}
inline void write1(const string&p,const string &s){FILE*f=fopen(p.c_str(),"w");if(f){fprintf(f,"%s\n",s.c_str());fclose(f);}}
inline bool exists(const string&p){return access(p.c_str(),F_OK)==0;}
inline string leaf(const string&p){return p.substr(p.rfind('/')+1);}
inline string titleof(const string&p){auto f=leaf(p);return f.substr(0,f.rfind('.'));}
inline string stamp(int sec){sec=max(sec,0);char s[32];snprintf(s,sizeof s,"%02d:%02d",sec/60,sec%60);return s;}
inline long freemb(const string&p){struct statvfs v{};return statvfs(p.c_str(),&v)?0:((uint64_t)v.f_bavail*v.f_frsize>>20);}
inline bool mounted(){struct stat a{},b{};return !stat(TF,&a)&&!stat("/mnt",&b)&&a.st_dev!=b.st_dev;}
struct Bitmap {
    lv_image_dsc_t d{};
    vector<uint32_t> pix;
    void resize(int w,int h,bool alpha=false){
        pix.resize(w*h);
        d.header.magic=LV_IMAGE_HEADER_MAGIC;d.header.cf=alpha?LV_COLOR_FORMAT_ARGB8888:LV_COLOR_FORMAT_XRGB8888;
        d.header.w=w;d.header.h=h;d.header.stride=w*4;d.data_size=w*h*4;d.data=(const uint8_t*)pix.data();
    }
};
extern bool qa,quit;
extern int volume;void setvol(int n);void hud();void touch(int x,int y,bool down);void systemTick();
void presentMovie(Bitmap&);bool displayInit();void displayClose();void inputs();void capture();
enum Kind{VIDEO,PHOTO,RECORD,MUSIC,FILES,CALC,TIMER,LIGHT};
struct Entry{string path;int kind;long kb;};
extern vector<Entry> files;
void scan();bool picture(const string&,Bitmap&,int,int);
namespace av {
extern atomic<bool> active,paused,recording,busy,endedAudio;
extern atomic<int> elapsed,duration,level,frames;
extern string path;extern int pendingFrame;extern atomic<int> orientation;extern int frameAngle,frameMs;extern atomic<int> speed;extern atomic<bool> audioOnly;
void stop();void start(const string&,bool video);void seek(int sec);
bool frame(Bitmap&);string message();string quality();void record();int master();void master(int v);
}
namespace wifi {
struct Access{string name,id;int freq,db,security;};
extern vector<Access> list;
extern string report;
string current();string linkInfo();bool busy();void scan();void cancel();bool join(const Access&a,const string&key);bool poll();
extern bool keepAwake,disconnectIdle;
extern int64_t lastTraffic;
}
bool slideActive();
void beginSlide(int direction,bool manual=false);void slideTick();
void trackSlide(int distance);void releaseSlide(bool commit);
void cacheSlides(bool enable);
