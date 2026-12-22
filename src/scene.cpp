#include <fstream>
#include <filesystem>
#include <sys/syscall.h>
#include "common.hpp"
#include "dimming.hpp"
#include "glass.h"
#include "glass_scroll.hpp"
#include <functional>
#include <dirent.h>
#include <dlfcn.h>
#include <sys/wait.h>
#include <malloc.h>
#include <deque>
#include <random>
#include <cerrno>

bool qa=false,quit=false;
int volume=80,bright=80;
using Obj=lv_obj_t*;
using Fn=function<void()>;
using Drag=function<void(int,int)>;
constexpr int WHITE=0xffffff,SOFT=0xcfe1ff,INK=0x112344;
int BLUE=0x489dff;
const string BL="/sys/class/backlight/backlight/brightness",BAT="/sys/class/power_supply/g2-storage/";
#include "battery.inc"
const char *icons[]={"video","photo","rec","music","files","calc","timer","light","files","gear"};
const char *titles[]={"流影","拾光","拾音","听澜","文件","计算器","计时器","灯光","应用商店","设置"};
enum {HOME=10,PANEL,LIB,VIEW,PLAY,OTHER,APP,NET,CONFIRM_NET,INPUT,REMOVE_APP,TASKS,WIDGET,PACKAGE,THEME,STORE,SETTINGS,DEVICE,GUIDE,BROWSE,FILEOPS,POWER_LOG,ACTIVITY,INBOX,LOCK_PREFS,STAND_PREFS};
namespace stand {
int delay=30,desktop=60;
bool startup=false,automatic=false;
int64_t idle=0;
void input(){idle=nowms();}
const char* path(){return qa?"/run/glass-stand.qa":"/userdata/.glass-stand";}
void load(){
    int d,t;bool b;
    if(ifstream(path())>>b>>d>>t){
        startup=b;
        if(d==0||d==15||d==30||d==60||d==120||d==300)delay=d;
        if(t==0||t==15||t==30||t==60||t==120||t==300)desktop=t;
    }
    input();
}
}
namespace guard {
Obj sheet=nullptr;
bool enabled=true,media=true,preview=false;
int timeout=60;
const char* path(){return qa?"/run/glass-lock.qa":"/userdata/.glass-lock";}
void load(){
    bool e,m,p;int t;
    if(ifstream(path())>>e>>m>>p>>t){
        enabled=e;media=m;preview=p;
        if(t==0||t==15||t==30||t==60)timeout=t;
    }
}
}
int page=HOME,under=HOME,kind=MUSIC,offset=0,selected=0,appPage=0;
bool second=false,restartHome=false;
string launch,appdir,appname,ssid,track,err;
pid_t wireless=0;
map<int,const lv_font_t*> fonts;
const lv_font_t* font(int sz){
    auto&f=fonts[sz];if(f)return f;
    int px=clamp(abs(sz),12,114);
    const lv_font_t* prev=nullptr;
    auto add=[&](const char*file){
        auto face=lv_freetype_font_create((string(SHARE)+file).c_str(),LV_FREETYPE_FONT_RENDER_MODE_BITMAP,px,LV_FREETYPE_FONT_STYLE_NORMAL);
        if(face){face->fallback=prev;prev=face;}
    };
    if(sz<0){if(px<=34)prev=font(px);add("Inter.ttf");}
    else{if(px<=40){add("symbols.ttf");add("emoji.ttf");add("jp.ttf");}add("sc.otf");}
    f=prev;
    return f?f:LV_FONT_DEFAULT;
}
Obj root,statusLayer,head,net,power,clockText,dateText,wifiBtn,netIcon,wifiDesc,batIcon,charging;
Obj playIcon,progress,elapsedText,durationText,trackText,frameObj,volFill,brFill,volTxt,brTxt,recTime,notice,timerTxt;
Obj appBody;
Obj pop,popFill,popPct,popIcon;
map<string,Bitmap> textures;
Bitmap back,frame;
vector<unique_ptr<Bitmap>> thumbs;
vector<int> indices;
int64_t until=0,tickAt=0,alarmAt=0;
int remaining=300;
bool refreshing=false,wasRec=false,playingMovie=false;
struct Hit{int x,y,w,h;Fn tap;Drag slide;};
vector<Hit> hits;
void action(int x,int y,int w,int h,Fn cb,Drag drag={}){hits.push_back({x,y,w,h,cb,drag});}
#include "inbox.inc"
namespace journal {
const string tapFile="/userdata/.glass-tap-home";
bool tapHome=read1(tapFile)=="1";
const char* path(){return qa?"/run/glass-events.qa":"/run/glass-events";}
// Keep the event data minimal. No media paths, URLs, account or input text.
void add(const char *event,string id="-",int value=0){
    if(id.empty()||id.size()>96||id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789@._-")!=string::npos)id="-";
    struct stat st{};
    const char* mode=(!stat(path(),&st)&&st.st_size>=24576)?"w":"a";
    if(auto f=fopen(path(),mode)){
        fprintf(f,"%lld %s %s %d\n",(long long)time(nullptr),event,id.c_str(),value);
        fclose(f);
    }
}
string source(){
    switch(page){
    case APP:return leaf(appdir);
    case LIB:return "@"+to_string(kind);
    case VIEW:return "@1";
    case SETTINGS:case DEVICE:case GUIDE:case POWER_LOG:case ACTIVITY:case LOCK_PREFS:case STAND_PREFS:return "@9";
    case STORE:return "@8";
    case FILEOPS:case BROWSE:return "@4";
    case NET:case CONFIRM_NET:return "wifi";
    case PLAY:return "player";
    case PANEL:case INBOX:return "panel";
    case TASKS:return "tasks";
    case INPUT:return "keyboard";
    default:return page>=0&&page<=LIGHT?"@"+to_string(page):"-";
    }
}
}
void navlog(const char*what){
    FILE*f=fopen("/run/glass-navigation.log","a");if(!f)return;
    if(ftell(f)>32768){fclose(f);f=fopen("/run/glass-navigation.log","w");if(!f)return;}
    fprintf(f,"%lld pid=%d page=%d %s\n",(long long)nowms(),getpid(),page,what);fclose(f);
}
void render();void home();void backTo();void panel();void netPage();void widgetInfo();
Obj block(int x,int y,int w,int h,int r,int color,int opacity=255,Obj parent=nullptr){
    Obj o=lv_obj_create(parent?parent:root);lv_obj_remove_style_all(o);lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
    lv_obj_set_style_radius(o,r,0);lv_obj_set_style_bg_color(o,lv_color_hex(color),0);lv_obj_set_style_bg_opa(o,opacity,0);
    return o;
}
Obj frost(Obj obj){
    lv_obj_set_style_border_color(obj,lv_color_hex(0xe5f4ff),0);
    lv_obj_set_style_border_width(obj,1,0);lv_obj_set_style_border_opa(obj,68,0);
    return obj;
}
void change(Obj o,string s){if(o&&s!=lv_label_get_text(o))lv_label_set_text(o,s.c_str());}
Obj label(int x,int y,int w,int h,string s,int size,int color=WHITE,int align=1,Obj parent=nullptr){
    auto f=font(size);Obj o=lv_label_create(parent?parent:root);lv_obj_remove_style_all(o);
    lv_obj_set_style_text_font(o,f,0);lv_obj_set_style_text_color(o,lv_color_hex(color),0);
    lv_obj_set_style_text_align(o,align==1?LV_TEXT_ALIGN_CENTER:align?LV_TEXT_ALIGN_RIGHT:LV_TEXT_ALIGN_LEFT,0);
    lv_obj_set_width(o,w);lv_obj_set_height(o,f->line_height);lv_label_set_long_mode(o,LV_LABEL_LONG_DOT);
    lv_obj_set_pos(o,x,y+(h-f->line_height)/2);lv_label_set_text(o,s.c_str());return o;
}
bool texture(string n,Bitmap&b){
    FILE*f=fopen((string(SHARE)+n+".argb").c_str(),"rb");if(!f)return false;
    unsigned w,h;bool ok=fread(&w,4,1,f)&&fread(&h,4,1,f)&&w&&h&&w<=W&&h<=H;
    if(ok){b.resize(w,h,w<W);ok=fread(b.pix.data(),4,w*h,f)==w*h;}
    fclose(f);return ok;
}
Bitmap& tex(string n){auto&b=textures[n];if(b.pix.empty())texture(n,b);return b;}
void src(Obj o,Bitmap&b){if(!b.pix.empty())lv_image_set_src(o,&b.d);}
Obj imageAt(int cx,int cy,Bitmap&b,int size=0,Obj parent=nullptr){
    auto o=lv_image_create(parent?parent:root);src(o,b);
    int w=b.d.header.w,h=b.d.header.h;
    lv_obj_set_pos(o,cx-w/2,cy-h/2);if(size&&w&&size!=w)lv_image_set_scale(o,256*size/w);return o;
}
Obj icon(int x,int y,string n,int size=36,Obj parent=nullptr){return imageAt(x,y,tex(n),size,parent);}
void pill(int x,int y,int w,int h,string s,Fn fn,int c=WHITE,int op=36){
    frost(block(x,y,w,h,h/2,c,op));label(x,y,w,h,s,21);action(x,y,w,h,fn);
}
void width(Obj o,int n){if(o&&lv_obj_get_width(o)!=n)lv_obj_set_width(o,n);}
void setvol(int n){
    volume=clamp(n,0,100);av::master(volume);
    width(volFill,volume*344/100);change(volTxt,to_string(volume)+"%");
}
namespace style{extern int motion;}
void easeIn(Obj obj,int x,int from){
    if(!style::motion)return;
    lv_anim_t a;lv_anim_init(&a);lv_anim_set_var(&a,obj);
    lv_anim_set_exec_cb(&a,[](void*o,int32_t v){lv_obj_set_x((Obj)o,v);});
    lv_anim_set_values(&a,from,x);lv_anim_set_duration(&a,170);
    lv_anim_set_path_cb(&a,lv_anim_path_ease_out);lv_anim_start(&a);
}
namespace energy{void input();}
void hud(){
    stand::input();
    energy::input();
    if(!pop){
        pop=frost(block(396,258,70,308,35,0x12233e,206,lv_layer_top()));
        easeIn(pop,396,476);
        block(23,52,24,192,12,WHITE,43,pop);
        popFill=block(23,52,24,192,12,WHITE,255,pop);
        popPct=label(0,6,70,42,"",-18,WHITE,1,pop);
        popIcon=icon(35,274,"volume",29,pop);
    }
    int n=volume*192/100;
    width(popFill,24);lv_obj_set_height(popFill,n);lv_obj_set_y(popFill,244-n);
    change(popPct,to_string(volume)+"%");src(popIcon,tex(volume?"volume":"muted"));until=nowms()+2400;
}
void brightness(int n){
    bright=clamp(n,0,100);
    write1(BL,to_string(dimming::pwm(bright)));
    dimming::setWhite(dimming::white(bright));
    width(brFill,bright*(page==PANEL?344:153)/100);change(brTxt,to_string(bright)+"%");
}
bool online(){return !exists("/userdata/.glass-wifi-off")&&read1("/sys/devices/platform/g2-controls/wlan_disable")!="1";}
namespace standby {void forget();}
void toggle(){
    if(wireless>0)return;if(wifi::busy())wifi::cancel();bool on=online();
    standby::forget();
    wireless=fork();if(!wireless){execl("/usr/bin/g2-wifi","g2-wifi",on?"off":"on",nullptr);_exit(1);}
    ssid="";tickAt=0;
}
void status(){
    time_t t=time(nullptr);auto*a=localtime(&t);char b[64];
    snprintf(b,sizeof b,"%02d:%02d",a->tm_hour,a->tm_min);bool synced=a->tm_year>=124;string localTime=synced?b:"--:--";change(clockText,localTime);
    string day[]={"日","一","二","三","四","五","六"};
    change(dateText,!synced?"等待网络校时":to_string(a->tm_mon+1)+"月"+to_string(a->tm_mday)+"日   星期"+day[a->tm_wday]);
    bool on=online(),linked=on&&read1("/sys/class/net/wlan0/operstate")=="up";
    if(!linked)ssid.clear();
    static int64_t nextSSID=0;
    if(linked&&(ssid.empty()||nowms()>=nextSSID)){ssid=wifi::current();nextSSID=nowms()+10000;}
    string info=wireless>0?"切换中":!on?"已关闭":!ssid.empty()?ssid:"未连接";
    change(net,page==HOME?info:localTime);
    change(wifiDesc,info);
    if(wifiBtn)lv_obj_set_style_bg_color(wifiBtn,lv_color_hex(on?BLUE:0x485370),0);
    src(netIcon,tex(on?"wifi":"nowifi"));
    static int lastBat=100;
    auto pack=battery::sample();
    string reading=pack.text();
    auto mode=battery::state(pack);
    if(!reading.empty())lastBat=clamp(atoi(reading.c_str()),0,100);
    int bat=lastBat;
    if(qa&&exists("/run/glass.battery"))bat=clamp(atoi(read1("/run/glass.battery").c_str()),0,100);
    int tint=bat<=10?0xff4d59:bat<=20?0xffd248:WHITE;
    lv_obj_set_style_bg_color(batIcon,lv_color_hex(tint),0);
    lv_obj_set_style_text_color(power,lv_color_hex(tint),0);
    static bool warned;
    if(bat>4)warned=false;
    if(bat<=2&&!warned&&(qa||mode=="Discharging")&&!reading.empty()){
        warned=true;inbox::post("电池","电量极低，请接入电源","charge",0xff667d);Obj o=block(22,56,436,112,29,0x7e1530,247,lv_layer_top());
        label(0,10,436,50,"电量极低  "+to_string(bat)+"%",24,WHITE,1,o);
        label(0,58,436,38,"请立即接入电源并保存工作",19,WHITE,1,o);lv_obj_delete_delayed(o,7500);
    }
    bool plug=mode=="Charging";change(power,to_string(bat)+"%");
    width(batIcon,max(3,bat*26/100));
    if(plug)lv_obj_remove_flag(charging,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(charging,LV_OBJ_FLAG_HIDDEN);
}
void top(){
    netIcon=icon(38,29,"wifi",26);net=label(61,9,198,40,"",-18,WHITE,0);
    charging=icon(340,29,"charge",22);power=label(355,9,56,40,"",-17,WHITE,2);
    block(419,20,32,18,5,WHITE,100);block(452,25,3,8,2,WHITE,175);batIcon=block(422,23,26,12,3,WHITE);
    if(page!=HOME&&page!=PANEL){
        icon(42,91,"back",32);
        action(0,54,90,76,[]{auto origin=journal::source();backTo();if(page==HOME)journal::add("button",origin);});
    }
    block(168,831,144,6,3,WHITE,213);
    if(journal::tapHome)action(153,818,174,35,[]{navlog("bottom-tap");journal::add("tap",journal::source());home();});
}
void openPage(int p){page=p;render();}
void panel(){if(page==INBOX){openPage(PANEL);return;}if(page!=PANEL&&page!=INPUT){under=page;openPage(PANEL);}}
void usbMenu();
void audioCard(int y);
namespace style{void card(int,int,int,int,int);void enter();}
namespace browser{void start();extern bool launched;}
namespace settings{extern bool fromSettings;}
#include "indicator.inc"
void controls(){
    for(int x:{22,246})style::card(x,126,212,110,32);
    style::card(22,258,436,201,32);style::card(22,481,436,136,32);style::card(22,638,436,126,32);
    pill(154,61,74,50,"主题",style::enter);

    pill(235,61,68,50,"USB",usbMenu);
    pill(310,61,72,50,"通知",[]{openPage(INBOX);});
    inbox::dot=block(367,60,13,13,7,0xff6179);
    if(!inbox::unread)lv_obj_add_flag(inbox::dot,LV_OBJ_FLAG_HIDDEN);
    label(24,54,124,62,"控制中心",27,WHITE,0);
    icon(425,86,"up",30);action(380,51,94,70,backTo);
    wifiBtn=block(41,143,51,51,26,BLUE);icon(66,168,"wifi",32);
    label(104,141,125,50,"Wi-Fi",-23,WHITE,0);wifiDesc=label(45,192,165,34,"",18,SOFT,0);
    action(22,126,75,110,toggle);action(97,126,137,110,netPage);icon(213,169,"arrow",23);
    block(264,143,51,51,26,0xde658d);icon(289,168,volume?"volume":"muted",30);
    label(326,141,120,50,volume?"声音":"静音",23,WHITE,0);label(267,192,170,34,volume?"轻触静音":"恢复音量",18,SOFT,0);
    action(246,126,212,110,[]{static int before=65;if(volume){before=volume;setvol(0);}else setvol(before);render();});
    for(int i=0;i<2;i++){
        int y=274+90*i,v=i?volume:bright;
        icon(62,y+20,i?"volume":"sun",33);label(93,y,120,40,i?"音量":"亮度",21,WHITE,0);
        auto t=label(322,y,99,40,to_string(v)+"%",-21,WHITE,2);
        block(68,y+49,344,22,11,WHITE,55);auto fill=block(68,y+49,344*v/100,22,11,WHITE);
        if(i){volFill=fill;volTxt=t;}else {brFill=fill;brTxt=t;}
        action(36,y+32,408,60,{},[i](int x,int){int v=(x-68)*100/344;if(i)setvol(v);else brightness(v);});
    }
    indicator::control();
    if(av::active&&!av::recording&&(!playingMovie||av::path.rfind("https://",0)==0)){audioCard(641);return;}
    label(46,648,390,44,"存储空间",21,WHITE,0);
    label(46,691,390,28,mounted()?"TF 卡   可用 "+to_string(freemb(TF))+" MB":"TF 卡   未挂载",18,SOFT,0);
    label(46,720,390,28,"应用可用 "+to_string(freemb("/userdata"))+" MiB    缓存余 "+to_string(freemb("/oem"))+" MiB",18,SOFT,0);
    if(under!=APP&&under!=RECORD&&under!=INPUT)action(22,638,436,126,[]{if(playingMovie){av::stop();playingMovie=false;}browser::start();});
}

vector<string> apps(){
    vector<string> ids;DIR*d=opendir(APPS);
    if(d){while(auto*p=readdir(d)){
        string id=p->d_name;
        if(id.empty()||id[0]=='.'||id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-")!=string::npos)continue;
        string dir=string(APPS)+"/"+id;
        if(exists(dir+"/app.so")&&!read1(dir+"/name").empty()&&read1(dir+"/abi")=="1")ids.push_back(id);
    }closedir(d);}
    sort(ids.begin(),ids.end());return ids;
}
bool thumb(string p,int x,int y,int w,int h){
    auto b=make_unique<Bitmap>();if(!picture(p,*b,w,h))return false;
    if(w==80||w==60)b->d.header.cf=LV_COLOR_FORMAT_ARGB8888;
    imageAt(x,y,*b);thumbs.push_back(move(b));return true;
}
void heading(string);void remember(string);
void library(int k){
    kind=k;remember("@"+to_string(k));offset=0;scan();openPage(LIB);
}
void remember(string);
namespace runtime{void stop();}
#include "playlist.inc"
GlassScroll strip;
map<int,vector<unique_ptr<Bitmap>>> rowImages;
#include "danmaku.inc"
int (*appBack)()=nullptr;
void (*reopenApp)()=nullptr;
#include "keyboard.inc"
#include "runtime.inc"
#include "theme.inc"
namespace shop{void enter(int,string);void manage(string);bool locked(const string&);void mark(int,int,int,Obj);}
namespace settings{void start();}
namespace browser{void start();}
#include "shell.inc"
#include "store.inc"
#include "energy.inc"
namespace charge {
Obj sheet=nullptr;
bool enabled=true;
const char* prefs(){return qa?"/run/glass-charge.qa":"/userdata/.glass-charge";}
void preview();
}
#include "settings.inc"
void audioCard(int y){
    bool online=runtime::audible();
    if(!online){
        if(!track.empty()&&!exists(track))track.clear();
        if(av::active&&!playingMovie&&!av::recording)track=av::path;
        if(track.empty())for(auto&e:files)if(e.kind==MUSIC){track=e.path;break;}
    }
    if(!online||!thumb(string(APPS)+"/"+runtime::owner+"/icon.png",81,y+58,60,60))
        icon(81,y+58,"sleeve",73);
    label(130,y+8,182,29,online?appTitle(runtime::owner):titles[MUSIC],17,SOFT,0);
    trackText=label(130,y+36,180,44,online?remoteTitle:track.empty()?"选择歌曲":titleof(track),21,WHITE,0);
    block(130,y+90,291,5,3,WHITE,48);progress=block(130,y+90,0,5,3,WHITE);
    frost(block(314,y+22,59,59,30,WHITE,48));playIcon=icon(343,y+51,"play",37);
    icon(413,y+51,online?"cancel":"next",online?28:35);
    action(22,y,280,113,[online]{if(online)runtime::resume();else runApp("@3");});
    action(307,y+7,72,83,[online]{if(online||av::active)av::paused=!av::paused;else playTrack(false);});
    action(381,y+7,72,83,[online]{if(online){runtime::stop();if(page==PANEL&&under==PLAY)under=APP;render();}else playTrack(true);});
}

#include "inbox-ui.inc"
void desktop(){
    layout();
    dateText=label(0,64,480,50,"",23);clockText=label(0,101,480,126,"",-108);
    style::card(22,263,436,118,34);style::card(18,710,444,104,50);
    if(widget&&!runtime::audible()&&!(av::active&&!av::recording))customWidget();else audioCard(263);
    grid();
    wifiBtn=block(41,733,59,59,30,BLUE);icon(70,762,"wifi",37);action(18,710,97,104,toggle);action(0,0,200,52,netPage);
    block(126,735,230,54,27,INK,70);icon(151,762,"sun",31);
    block(177,755,153,14,7,WHITE,64);brFill=block(177,755,bright*153/100,14,7,WHITE);
    action(146,715,213,67,{},[](int x,int){brightness((x-177)*100/153);});
    block(380,733,59,59,30,WHITE,55);icon(409,762,"gear",40);action(360,710,102,104,settings::start);
}
void heading(string s){label(86,59,308,62,s,28);}
#include "packages.inc"
extern int landscape;extern bool remote,overlay;
namespace single {void reset();}
void selectFile(int index){
    single::reset();
    landscape=0;remote=false;overlay=true;
    selected=index;auto&e=files[indices[index]];
    if(e.kind==FILES){if(packages::worker<=0){packages::file=e.path;packages::run(false);}return;}
    if(e.kind==PHOTO)openPage(VIEW);
    else{
        playingMovie=e.kind==VIDEO;
        if(e.kind==MUSIC&&e.path.find("/Recordings/")==string::npos){
            track=e.path;songs::collect(track);remember("@3");
        }
        if(!av::active||av::path!=e.path){runtime::stop();playingMovie=e.kind==VIDEO;av::speed=100;frame=Bitmap{};av::start(e.path,playingMovie);}
        openPage(PLAY);
    }
}
void listing(){
    static const char *const mediaNames[]={"视频","照片","录音","音乐","文件"};
    heading(kind==RECORD?"拾音 · 录音列表":titles[kind]);
    indices.clear();for(int i=0;i<int(files.size());i++)if(kind==FILES||files[i].kind==kind)indices.push_back(i);
    int total=indices.size(),cols=kind==PHOTO?3:1,step=kind==PHOTO?184:81;
    label(28,132,428,41,string(mounted()?"TF 卡":"未插入 TF 卡")+"     ·     "+to_string(total)+" 项",18,SOFT,0);
    if(!total){icon(240,341,icons[kind],80);label(0,402,480,56,"暂无"+string(mediaNames[kind]),24);label(12,470,456,40,kind==FILES?"安装包放入 TF 卡的 Apps 文件夹":"请将文件放入 TF 卡",18,SOFT);return;}
    strip.init(root,179,621,step,(total+cols-1)/cols,offset);
    strip.drop=[](int row){rowImages.erase(row);};
    strip.build=[cols,total](Obj row,int j){
        for(int c=0;c<cols&&j*cols+c<total;c++){
            int i=j*cols+c;auto&e=files[indices[i]];
            if(cols==3){
                int x=23+c*147;block(x,0,139,172,19,WHITE,30,row);
                auto b=make_unique<Bitmap>();
                if(picture(e.path,*b,130,132)){
                    imageAt(x+69,71,*b,0,row);rowImages[j].push_back(move(b));
                }else label(x,0,139,140,"无法预览",18,WHITE,1,row);
                label(x+5,138,129,30,titleof(e.path),16,WHITE,1,row);
            }else{
                frost(block(22,0,436,73,21,WHITE,style::opacity()/4,row));icon(63,36,icons[e.kind],49,row);
                label(103,4,304,36,leaf(e.path),20,WHITE,0,row);
                label(103,39,304,29,string(e.path.find(TF)==0?"TF 卡":"内部")+"    ·    "+to_string(e.kb)+" KB",16,SOFT,0,row);
                icon(425,36,"arrow",24,row);
            }
        }
    };
    strip.hit=[step,cols,total](int x,int y){
        if(x<22||x>=458||y<0||y%step>=(cols==3?172:73))return;
        int i=y/step*cols+(cols==3?(x-22)/147:0);
        if(i<total){offset=strip.position();selectFile(i);}
    };
    strip.paint();
}
#include "browser.inc"
void stepFile(int dir){
    int n=indices.size();
    for(int j=1;j<=n;j++){int i=(selected+dir*j+n)%n;
        if(files[indices[i]].kind==files[indices[selected]].kind){if(i==selected&&page==PLAY)av::stop();selectFile(i);return;}}
}
namespace single {
Obj photo=nullptr;
int zoom=1,px=0,py=0,startX,startY,turns=0;
int64_t tapAt=0;
int lastX,lastY;
void place(int x,int y){
    if(!photo||thumbs.empty())return;
    auto &d=thumbs.back()->d.header;
    int mx=max(0,(int(d.w)-456)/2),my=max(0,(int(d.h)-536)/2);
    px=clamp(x,-mx,mx);py=clamp(y,-my,my);
    lv_obj_set_pos(photo,(456-int(d.w))/2+px,(536-int(d.h))/2+py);
}
void reset(){zoom=1;px=py=turns=0;tapAt=0;photo=nullptr;}
void rotatePhoto(Bitmap &b){
    if(!turns)return;
    if(turns==2){reverse(b.pix.begin(),b.pix.end());return;}
    int w=b.d.header.w,h=b.d.header.h;
    auto original=move(b.pix);b.resize(h,w);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)
        b.pix[turns==1?x*h+h-1-y:(w-1-x)*h+y]=original[y*w+x];
}
void scale(int z,int x=240,int y=403){
    z=clamp(z,1,3);
    px=(px+240-x)*z/zoom+x-240;py=(py+403-y)*z/zoom+y-403;
    zoom=z;tapAt=0;render();
}
bool pan(int sx,int sy,int x,int y,bool down){
    if(!photo||sx<36||sx>443||sy<135||sy>=671)return false;
    int dx=x-sx,dy=y-sy;
    if(zoom>1)place(startX+dx,startY+dy);
    if(!down){
        if(abs(dx)<18&&abs(dy)<18){
            auto t=nowms();
            if(tapAt&&t-tapAt<370&&abs(x-lastX)<48&&abs(y-lastY)<48)scale(zoom==1?2:1,x,y);
            else{tapAt=t;lastX=x;lastY=y;}
            return true;
        }
        tapAt=0;
    }
    return zoom>1;
}
}
void viewer(){
    using namespace single;
    auto&e=files[indices[selected]];
    label(84,55,270,48,leaf(e.path),22);
    struct stat info{};
    string bytes=stat(e.path.c_str(),&info)?"":("    ·    "+shop::sizeText(info.st_size));
    label(84,99,270,30,to_string(selected+1)+" / "+to_string(indices.size())+bytes,16,SOFT);
    pill(366,64,93,52,"旋转",[]{turns=(turns+1)%4;px=py=0;tapAt=0;render();});
    auto clip=block(12,135,456,536,0,INK,58);
    auto b=make_unique<Bitmap>();
    if(picture(e.path,*b,(turns%2?536:456)*zoom,(turns%2?456:536)*zoom)){
        rotatePhoto(*b);
        if(qa)fprintf(stderr,"preview rotation=%d w=%u h=%u zoom=%d\n",turns*90,b->d.header.w,b->d.header.h,zoom);
        photo=imageAt(228,268,*b,0,clip);thumbs.push_back(move(b));place(px,py);
    }else{photo=nullptr;label(0,370,480,56,"无法预览，尝试缩小",20);}
    pill(24,684,103,50,"−",[]{scale(zoom-1);});
    pill(140,684,200,50,zoom==1?"双击放大":to_string(zoom)+"×  ·  还原",[]{scale(zoom==1?2:1);});
    pill(353,684,103,50,"+",[]{scale(zoom+1);});
    pill(24,747,106,55,"上一张",[]{stepFile(-1);});pill(350,747,106,55,"下一张",[]{stepFile(1);});
    pill(140,747,200,55,"设为壁纸",[p=e.path]{style::setPhoto(p);},BLUE,203);
}
int landscape=0;
bool overlay=true;
int64_t hideAt=0;
string remoteTitle;
bool remote=false;
void setOrientation(int n){
    av::orientation=n;write1("/userdata/.glass-orientation",to_string(n));
    overlay=true;hideAt=nowms()+3000;
    if(av::active)av::paused=false;
    render();
}
void toggleMovie(){
    if(av::active)av::paused=!av::paused;
    else if(remote){runtime::owner=leaf(appdir);av::start(av::path,true);}
    else selectFile(selected);
    hideAt=nowms()+3300;
}
constexpr int rates[]={75,100,125,150,200};
string speedName(int r){
    switch(r){case 75:return "0.75x";case 125:return "1.25x";case 150:return "1.5x";case 200:return "2x";default:return "1x";}
}
void setSpeed(int r){av::speed=r;hideAt=nowms()+3500;render();}
void nextSpeed(){for(int r:rates)if(r>av::speed){setSpeed(r);return;}setSpeed(75);}
void danmaku(){dm::toggle();hideAt=nowms()+3500;render();}
string dmTitle(){return !dm::enabled?"弹幕 关":!dm::state.empty()?dm::state:"弹幕 开";}
// Rasterize each bar only when its labels or geometry change. LVGL then
// blends a small ARGB image without rotating the widget tree every frame.
struct CachedBar{
    Obj source,image=nullptr;
    Bitmap rotated;
    int y;
    bool cw;
    CachedBar(Obj p,int top,bool right):source(p),y(top),cw(right){}
    void update(){
        auto snap=lv_snapshot_take(source,LV_COLOR_FORMAT_ARGB8888);
        if(!snap)return;
        int w=snap->header.w,h=snap->header.h;
        rotated.resize(h,w,true);
        for(int j=0;j<h;j++){
            auto line=(const uint32_t*)(snap->data+j*snap->header.stride);
            for(int i=0;i<w;i++)rotated.pix[cw?i*h+h-1-j:(w-1-i)*h+j]=line[i];
        }
        lv_draw_buf_destroy(snap);
        if(!image){
            image=lv_image_create(root);src(image,rotated);
            lv_obj_set_pos(image,cw?480-y-h:y,22);
        }else lv_obj_invalidate(image);
    }
};
vector<unique_ptr<CachedBar>> controlsCache;
CachedBar *timeline=nullptr;
Obj dmLabel=nullptr;
void movieWide(){
    hits.clear();block(0,0,W,H,0,0);
    frameObj=lv_image_create(root);
    if(!frame.pix.empty()){src(frameObj,frame);lv_obj_set_pos(frameObj,240-frame.d.header.w/2,427-frame.d.header.h/2);}
    action(0,0,W,H,[]{overlay=!overlay;hideAt=nowms()+3500;render();});
    if(!overlay)return;
    bool cw=landscape==90;
    auto strip=[&](int y,int h){
        auto p=frost(block(0,-150,810,h,25,0x10203c,196));
        controlsCache.push_back(make_unique<CachedBar>(p,y,cw));
        return p;
    };
    auto hit=[&](int x,int y,int w,int h,Fn fn){
        action(cw?480-y-h:y,cw?22+x:832-x-w,h,w,fn);
    };
    auto a=strip(17,62);
    label(0,0,99,62,"‹ 返回",21,WHITE,1,a);hit(0,17,99,62,backTo);
    label(100,0,312,62,remote?(av::quality()+"  "+remoteTitle):leaf(av::path),19,WHITE,0,a);
    for(int i=0;i<4;++i){
        int x=428+i*94;
        if(i==av::orientation)block(x,8,90,46,22,BLUE,225,a);
        label(x,0,90,62,i==0?"自动":i==1?"竖屏":i==2?"右转":"左转",20,WHITE,1,a);
        hit(x,12,94,74,[i]{setOrientation(i);});
    }
    if(remote){
        auto bar=strip(313,60);
        for(int i=0;i<5;i++){
            int x=8+i*119,r=rates[i];
            if(r==av::speed)block(x,6,115,46,22,BLUE,213,bar);
            label(x,0,115,58,speedName(r),-20,WHITE,1,bar);
            hit(x,311,119,64,[r]{setSpeed(r);});
        }
        if(!dm::cid.empty()){
            if(dm::enabled)block(612,6,188,46,22,0x00a78e,211,bar);
            dmLabel=label(612,0,188,58,dmTitle(),19,WHITE,1,bar);hit(610,311,200,64,danmaku);
        }
    }
    auto b=strip(387,76);timeline=controlsCache.back().get();
    playIcon=icon(46,38,"pause",38,b);hit(0,380,94,93,toggleMovie);
    elapsedText=label(85,0,94,76,"",-18,WHITE,1,b);durationText=label(705,0,98,76,"",-18,WHITE,1,b);
    block(190,34,501,8,4,WHITE,75,b);progress=block(190,34,0,8,4,WHITE,255,b);
    action(cw?36:378,cw?197:126,66,531,{},[cw](int,int y){
        int n=clamp((cw?y-22:832-y)-190,0,501);width(progress,n);if(timeline)timeline->update();hideAt=nowms()+3500;
    });
    if(!av::message().empty()){auto c=strip(remote?250:327,52);notice=label(0,0,810,52,av::message(),18,SOFT,1,c);}
    for(auto&bar:controlsCache)bar->update();
}
void recordArt(const string&path){
    // Static layers avoid a new animation timer during music playback.
    frost(block(82,155,316,316,158,0x0b1226,230));
    for(int i=0;i<10;i++){
        int r=147-i*7;
        auto groove=block(240-r,313-r,2*r,2*r,r,0,0);
        lv_obj_set_style_border_color(groove,lv_color_hex(i%3?0xa2bded:0xffffff),0);
        lv_obj_set_style_border_width(groove,1,0);
        lv_obj_set_style_border_opa(groove,i%3?27:52,0);
    }
    block(158,231,164,164,82,BLUE,139);
    auto folder=filesystem::path(path).parent_path();
    auto stem=filesystem::path(path).stem().string();
    if(runtime::freeKB()>24576){
        for(auto &file:vector<string>{stem+".jpg",stem+".png","cover.jpg","cover.png","folder.jpg"}){
            if(file.find('/')!=string::npos)continue;
            string name=(folder/file).string();
            struct stat st{};
            if(lstat(name.c_str(),&st)||!S_ISREG(st.st_mode)||st.st_size>2097152)continue;
            auto b=make_unique<Bitmap>();
            if(!picture(name,*b,174,174))continue;
            auto cover=block(164,237,152,152,76,INK,255);
            lv_obj_set_style_clip_corner(cover,true,0);
            imageAt(76,76,*b,0,cover);thumbs.push_back(move(b));
            if(qa)fprintf(stderr,"music artwork loaded\n");
            return;
        }
    }
    icon(240,313,"music",96);
}
void player(){
    if(playingMovie&&landscape){movieWide();return;}
    Entry e=remote?Entry{remoteTitle+".mp4",VIDEO,0}:files[indices[selected]];heading(titles[e.kind]);
    if(playingMovie){for(int i=0;i<4;i++)pill(24+109*i,127,102,49,i==0?"自动":i==1?"竖屏":i==2?"右转":"左转",[i]{setOrientation(i);},i==av::orientation?BLUE:WHITE,i==av::orientation?218:38);frameObj=lv_image_create(root);if(!frame.pix.empty()){src(frameObj,frame);lv_obj_set_pos(frameObj,240-frame.d.header.w/2,369-frame.d.header.h/2);}}
    else if(e.kind==MUSIC)recordArt(e.path);
    else{block(84,168,312,312,66,WHITE,24);icon(240,324,"rec",268);}
    bool isSong=e.kind==MUSIC&&songs::valid()&&e.path==track;
    if(isSong){
        pill(362,63,99,53,"曲库",[]{browser::launched=false;library(MUSIC);});
        pill(27,501,202,54,songs::modes[songs::mode],songs::cycle,BLUE,172);
        pill(243,501,210,54,"列表  "+to_string(songs::pos+1)+" / "+to_string(songs::queue.size()),songs::showList);
    }
    label(20,566,440,51,titleof(e.path),23);
    notice=label(0,609,480,39,"",18,SOFT);
    block(36,653,408,9,5,WHITE,58);progress=block(36,653,0,9,5,WHITE);
    elapsedText=label(36,668,100,29,"",-18,SOFT,0);durationText=label(344,668,100,29,"",-18,SOFT,2);
    action(36,627,408,64,[]{},[](int x,int){width(progress,clamp(x-36,0,408));});
    block(197,704,86,86,43,BLUE);playIcon=icon(240,747,"pause",50);
    if(!remote){lv_image_set_rotation(icon(120,747,"next",44),1800);icon(360,747,"next",44);
    action(70,696,100,100,[isSong]{if(isSong)songs::advance(-1);else stepFile(-1);});action(310,696,100,100,[isSong]{if(isSong)songs::advance(1);else stepFile(1);});}
    else{
        pill(26,717,145,60,"倍速 "+speedName(av::speed),nextSpeed);
        if(!dm::cid.empty())pill(308,717,153,60,dmTitle(),danmaku,dm::enabled?0x00a78e:WHITE,dm::enabled?206:36);
    }
    action(182,696,116,104,toggleMovie);
}
namespace single {
int seekTo=-1,initial=0,vol=0,light=0,mode=0;
Obj toast=nullptr,text=nullptr;
void cancel(){
    seekTo=-1;mode=0;
    if(toast){lv_obj_delete(toast);toast=text=nullptr;}
}
void start(){
    cancel();initial=av::elapsed;vol=volume;light=bright;startX=px;startY=py;
}
bool movie(int sx,int sy,int x,int y,bool down){
    if(!playingMovie||!av::active||sy<70||sy>=782||sx<36||sx>443){cancel();return false;}
    int dx=x-sx,dy=y-sy;
    int along=landscape?(landscape==90?dy:-dy):dx;
    int upward=landscape?(landscape==90?dx:-dx):-dy;
    int across=landscape?(landscape==90?sy:854-sy):sx;
    int height=landscape?(landscape==90?480-sx:sx):sy;
    if(!mode){
        if((landscape&&overlay&&(height<92||height>=306))||(!landscape&&(height<184||height>555)))return false;
        if(max(abs(along),abs(upward))<24)return false;
        mode=abs(along)>abs(upward)?1:across<(landscape?427:240)?2:3;
    }
    int d=av::duration;
    string s;
    if(mode==1){
        if(d>0){
            int window=clamp(d,10,120);
            seekTo=clamp(initial+along*window/(landscape?720:390),0,d-1);
            s=stamp(seekTo)+"   /   "+stamp(d);
        }else s="此视频不可定位";
    }else if(mode==2){
        int v=clamp(light+upward/3,0,100);if(v!=bright)brightness(v);
        s="亮度   "+to_string(v)+"%";
    }else{
        int v=clamp(vol+upward/3,0,100);if(v!=volume)setvol(v);
        s="音量   "+to_string(v)+"%";
    }
    if(down){
        hideAt=nowms()+2500;
        if(!toast){
            toast=frost(block(108,376,264,74,30,INK,232,lv_layer_top()));
            text=label(0,0,264,74,s,22,WHITE,1,toast);
            if(landscape){lv_obj_set_style_transform_pivot_x(toast,132,0);lv_obj_set_style_transform_pivot_y(toast,37,0);lv_obj_set_style_transform_rotation(toast,landscape==90?900:2700,0);}
        }
        change(text,s);
    }else{
        if(seekTo>=0)av::seek(seekTo);
        cancel();hideAt=nowms()+2000;
    }
    return true;
}
}
Obj bars[39];int sound[39]{};
void recorder(){
    heading(titles[RECORD]);icon(432,90,"list",34);action(387,53,93,80,[]{if(!av::recording)library(RECORD);});
    recTime=label(0,175,480,110,"00:00",-76);
    bool rec=av::recording;wasRec=rec;
    label(10,284,460,46,rec?"正在录制到 TF 卡":(mounted()?"保存到 TF 卡":"请插入 TF 卡后录音"),19,SOFT);
    for(int i=0;i<39;i++)bars[i]=block(47+i*10,427,5,5,3,0xff6285,240);
    notice=label(12,542,456,54,rec?"轻触停止并保存":err.empty()?"轻触开始录音":err,21);
    block(181,624,118,118,59,WHITE,217);block(185,628,110,110,55,INK);
    block(rec?215:192,rec?658:635,rec?50:96,rec?50:96,rec?12:48,0xff375a);
    action(160,600,160,160,[]{
        if(av::recording){av::stop();err=av::message();inbox::post(titles[RECORD],err.empty()?"录音已保存到 TF 卡":"录音未能保存","rec");if(err.empty())library(RECORD);else render();}
        else {err="";av::record();if(!av::recording)err=av::message();render();}
    });
}

void calculator(){
    heading("计算器");
    static string value="0",op;static double acc=0;static bool replace=true;
    auto result=label(20,143,438,95,value,-50,WHITE,2);
    const string keys[]={"AC","⌫","%","÷","7","8","9","×","4","5","6","−","1","2","3","+","±","0",".","="};
    for(int i=0;i<20;i++){
        int x=25+i%4*110,y=251+i/4*109;string k=keys[i];
        block(x,y,99,97,48,i%4==3?BLUE:WHITE,i%4==3?230:i<3?70:35);
        label(x,y,99,97,k=="⌫"?"退格":k,30);
        action(x,y,99,97,[k,result]{
            auto fmt=[](double d){char buf[40];snprintf(buf,sizeof buf,"%.10g",d);return string(isfinite(d)?buf:"错误");};
            if(k=="AC"||value=="错误"){value="0";op="";replace=true;acc=0;}
            else if(k=="⌫"){if(!replace&&value.size()>1)value.pop_back();else value="0";if(value=="-")value="0";}
            else if(k=="%"||k=="±"){value=fmt(atof(value.c_str())*(k=="%"?.01:-1));}
            else if(k=="."||isdigit((unsigned char)k[0])){
                if(replace)value="0";replace=false;
                if(k=="."){if(value.find('.')==string::npos)value+=".";}
                else if(value.size()<11){if(value=="0")value="";value+=k;}
            }else{
                double b=atof(value.c_str());
                if(!replace&&!op.empty()){acc=op=="+"?acc+b:op=="−"?acc-b:op=="×"?acc*b:acc/b;value=fmt(acc);}
                else acc=b;
                op=k=="="?"":k;replace=true;
            }
            change(result,value);
        });
    }
}
void timerpage(){
    heading("计时器");block(58,178,364,364,182,WHITE,33);block(68,188,344,344,172,INK,160);
    timerTxt=label(0,294,480,131,stamp(remaining),-76);
    pill(37,575,126,64,"− 1 分",[]{if(!alarmAt){remaining=max(0,remaining-60);render();}});
    pill(177,575,126,64,"+ 1 分",[]{if(!alarmAt){remaining=min(5999,remaining+60);render();}});
    pill(317,575,126,64,"+ 10 秒",[]{if(!alarmAt){remaining=min(5999,remaining+10);render();}});
    pill(45,679,178,79,"重置",[]{alarmAt=0;remaining=300;render();});
    pill(257,679,178,79,alarmAt?"暂停":"开始",[]{alarmAt=alarmAt?0:nowms()+max(remaining,1)*1000;render();},BLUE,230);
}
string pendingURL,pendingCid;
int requestPlay(const char*url,const char*title){
    if(page!=APP||!url||strncmp(url,"https://",8)||strlen(url)>16384)return -1;
    pendingCid.clear();pendingURL=url;remoteTitle=title?title:"视频";return 0;
}
int requestBili(const char*url,const char*title,const char*cid){
    if(requestPlay(url,title))return -1;
    if(cid&&*cid&&strlen(cid)<=20&&strspn(cid,"0123456789")==strlen(cid))pendingCid=cid;
    return 0;
}
void extension(){heading(appname);runtime::show();}
namespace interactive {int mode=0;bool prepare=false,restoring=false;}
void render(){
    static int last=-1,oldGrid=0;
    int dir=0;
    if(last!=-1&&style::motion&&!asleep&&!guard::sheet&&!charge::sheet&&(page==PANEL||last==PANEL||(page!=PLAY&&last!=PLAY))&&!dragging&&
       (last!=page||(page==HOME&&appPage!=oldGrid))&&runtime::freeKB()>18432){
        dir=last==page?(appPage>oldGrid?1:-1):
            last==THEME&&page==PANEL?-4:page==THEME?4:
            page==PANEL?2:last==PANEL?-2:
            page==TASKS||page==INPUT?3:page==HOME||last==INPUT?-3:
            (last==VIEW||last==CONFIRM_NET||last==PACKAGE)?-4:4;
    }
    bool fromInbox=last==INBOX;
    if(fromInbox&&page!=INBOX){inbox::removed.clear();inbox::restoreOffset=0;inbox::help=nullptr;}
    last=page;oldGrid=appPage;
    single::cancel();single::photo=nullptr;inbox::dot=nullptr;
    runtime::detach();
    if(page==PANEL&&under==LIB&&strip.active()&&!fromInbox)offset=strip.position();
    hits.clear();lv_obj_clean(root);controlsCache.clear();timeline=nullptr;dmLabel=nullptr;thumbs.clear();rowImages.clear();
    if(page!=PLAY&&!((page==PANEL||page==INBOX)&&under==PLAY))frame=Bitmap{};
    statline=statbar=chargeText=memlabel=nullptr;
    net=power=clockText=dateText=wifiBtn=netIcon=wifiDesc=batIcon=charging=nullptr;
    playIcon=progress=elapsedText=durationText=trackText=frameObj=volFill=brFill=volTxt=brTxt=recTime=notice=timerTxt=nullptr;
    if(page==HOME)malloc_trim(0);
    style::background();
    top();
    switch(page){
        case BROWSE:browser::draw();break;case FILEOPS:browser::options();break;
        case STORE:shop::draw();break;case SETTINGS:settings::draw();break;
        case DEVICE:settings::device();break;case GUIDE:settings::guide();break;
        case ACTIVITY:settings::activity();break;
        case LOCK_PREFS:settings::lockPrefs();break;
        case STAND_PREFS:settings::standPrefs();break;
        case INBOX:inbox::draw();break;
        case THEME:style::draw();break;case PACKAGE:packages::draw();break;case TASKS:tasks();break;case INPUT:ime::draw();break;case WIDGET:widgets();break;
        case NET:networks();break;case CONFIRM_NET:connectPage();break;
        case HOME:desktop();break;case PANEL:controls();break;case LIB:listing();break;case VIEW:viewer();break;
        case PLAY:player();break;case RECORD:recorder();break;case TIMER:timerpage();break;case CALC:calculator();break;
        case POWER_LOG:energy::view();break;case APP:extension();break;
    }
    for(auto&c:runtime::slots)if(c)runtime::notify(*c);
    status();tickAt=nowms()+1500;refreshing=true;
    if(interactive::prepare)beginSlide(interactive::mode,true);
    else if(!interactive::mode||!slideActive())beginSlide(dir);
    else if(interactive::restoring)beginSlide(0);
    cacheSlides(style::motion&&page!=PLAY&&runtime::freeKB()>20480);
}
void home(){
    stand::input();stand::automatic=false;
    navlog("home");settings::fromSettings=false;browser::launched=false;
    if(page==INPUT){ime::close(false);return;}editing=false;
    if(playingMovie)runtime::releaseVideo();
    if(av::recording||(!runtime::audible()&&av::path.find("/Recordings/")!=string::npos))runtime::stop();
    if(!runtime::audible())dm::clear();remote=false;pendingURL.clear();playingMovie=false;appPage=0;scan();openPage(HOME);
}
void backTo(){
    if(page==STAND_PREFS){openPage(LOCK_PREFS);return;}
    navlog("back");
    if(page==BROWSE||page==FILEOPS){browser::back();return;}
    if(browser::launched&&(page==PACKAGE||page==VIEW||page==PLAY||page==LIB)){
        if(playingMovie)runtime::stop();
        browser::list();return;
    }
    if(page==INPUT){ime::close(false);return;}
    if(page==STORE&&(shop::stage||!shop::chosen.empty())){shop::back();return;}
    if(page==STORE&&shop::origin==BROWSE){browser::list();return;}
    if(page==STORE&&shop::origin==DEVICE){openPage(DEVICE);return;}
    if(page==INBOX){openPage(PANEL);return;}
    if(page==POWER_LOG){openPage(DEVICE);return;}
    if(page==DEVICE||page==GUIDE||page==ACTIVITY||page==LOCK_PREFS||((page==STORE||page==NET||page==THEME)&&settings::fromSettings)){settings::start();return;}
    if(page==THEME){openPage(PANEL);return;}
    if(page==APP&&appBack&&appBack()){navlog("app-level");return;}
    if(page==PACKAGE){openPage(LIB);return;}
    if(page==CONFIRM_NET){openPage(NET);return;}
    if(page==PANEL){if(under==RECORD&&!av::recording)err=av::message();openPage(under);return;}
    if(page==PLAY&&remote){runtime::stop();openPage(APP);return;}
    if(page==PLAY||page==VIEW){
        if(playingMovie||files[indices[selected]].kind==RECORD)av::stop();
        playingMovie=false;
        int top=kind==PHOTO?selected/3*184:selected*81,h=kind==PHOTO?172:73;
        if(top<offset||top+h>offset+621)offset=top;
        openPage(LIB);return;
    }
    if(page==LIB&&kind==RECORD){openPage(RECORD);return;}
    home();
}

const string blankPath="/sys/class/backlight/backlight/bl_power";
// STI9287C can sustain the 98 ns minimum pulse but may not start on it.
// Prime while blanked and restore the actual level only after panel enable.
static int primeBacklight(){
    if(read1(blankPath)!="4")return 0;
    int raw=atoi(read1(BL).c_str());
    if(raw<=0||raw>=20)return 0;
    write1(BL,"20");
    return raw;
}
static void unblankBacklight(int restore){
    write1(blankPath,"0");
    if(!restore)return;
    usleep(65000);
    // Never undo an independent shutdown or low-voltage brightness change.
    if(read1(BL)=="20")write1(BL,to_string(restore));
    if(qa)fprintf(stderr,"backlight start=20 restore=%d actual=%s\n",restore,read1(BL).c_str());
}
Obj powerSheet;
bool asleep=false,pwrHeld=false,pwrLong=false,shutting=false;
int64_t pwrStart=0;
extern void displayPower(bool off,bool panelOnly=false);
extern void waitKeys(int timeout);
static bool resumeFilm;
#include "lock.inc"
namespace cable {void close();extern Obj sheet;}
#include "charging.inc"
namespace bottom {extern int64_t since;}
void sleepScreen(bool off){
    if(off==asleep)return;
    stand::input();
    charge::close(off);
    asleep=off;heldSince=0;
    standby::screen(off);
    energy::screen(off);
    if(off&&dragging){lv_obj_delete(ghost);ghost=nullptr;dragging=false;editing=false;render();}
    if(off){
        charge::contact=charge::skipTouch=false;
        if(!guard::sheet)resumeFilm=(playingMovie||runtime::audible())&&av::active&&!av::paused&&!runtime::allowScreen();
        bottom::since=0;
        cable::close();
        if(pop){lv_obj_delete(pop);pop=nullptr;}
        if(runtime::allowScreen())av::audioOnly=true;
        if(resumeFilm)av::paused=true;
        write1(blankPath,"4");
        displayPower(true);
        guard::clear();
    }else{
        int restore=primeBacklight();
        displayPower(false);
        if(guard::enabled)guard::open();else guard::resume();
        tickAt=0;
        lv_obj_invalidate(root);
        lv_refr_now(nullptr);
        unblankBacklight(restore);
    }
    fprintf(stderr,"screen %s\n",off?"off":"on");
}
void closePower(){
    if(powerSheet){lv_obj_delete(powerSheet);powerSheet=nullptr;}
    if(guard::sheet){guard::held=false;guard::touched=nowms();}
}
void showPower(){
    if(shutting)return;
    charge::close(!asleep);
    if(runtime::gameMode()==2){auto app=runtime::front();app->contacts(nullptr,0);}
    sleepScreen(false);closePower();heldSince=0;
    if(dragging){lv_obj_delete(ghost);ghost=nullptr;dragging=false;editing=false;render();}
    powerSheet=block(0,0,480,854,0,0x060e22,194,lv_layer_top());
    auto sheet=frost(block(26,167,428,520,51,0x263e63,210,powerSheet));
    easeIn(sheet,26,100);
    label(0,22,428,74,"电源",30,WHITE,1,sheet);
    for(int i=0;i<4;i++){
        int y=114+i*94;
        block(28,y,372,77,38,i==0?0xe64561:i==1?BLUE:WHITE,i<2?217:32,sheet);
        label(28,y,372,77,i==0?"关机":i==1?"重新启动":i==2?"息屏":"取消",24,WHITE,1,sheet);
    }
    fprintf(stderr,"power menu\n");
}
void cancelPowerKey(){pwrHeld=pwrLong=false;pwrStart=0;}
void powerKey(bool down){
    stand::input();
    if(shutting)return;
    if(down&&!pwrHeld){pwrStart=nowms();pwrHeld=true;pwrLong=false;return;}
    if(!down&&pwrHeld){
        pwrHeld=false;
        if(!pwrLong){
            if(nowms()-pwrStart>=1000)showPower();
            else if(powerSheet)closePower();
            else if(runtime::gameMode()){
                if(auto app=runtime::front()){auto id=app->id;journal::add("power",id);home();runtime::close(id);}
            }
            else sleepScreen(!asleep);
        }
    }
}
void powerTouch(int x,int y,bool down){
    static int initial=-1;
    if(asleep||shutting||pwrHeld){initial=-1;return;}
    int button=(x>=54&&x<426&&y>=281&&y<640&&(y-281)%94<77)?(y-281)/94:-2;
    if(down){if(initial==-1)initial=button;else if(initial!=button)initial=-3;return;}
    int start=initial;initial=-1;
    if(start!=button)return;
    closePower();
    if(button==2){sleepScreen(true);return;}
    if(button!=0&&button!=1)return;
    shutting=true;
    powerSheet=block(0,0,480,854,0,0x071129,255,lv_layer_top());
    label(0,367,480,95,button?"正在重新启动…":"正在关机…",28,WHITE,1,powerSheet);
    lv_refr_now(nullptr);av::stop();wifi::cancel();sync();
    int r=system(button?"/sbin/reboot":"/sbin/poweroff");
    if(r!=0){shutting=false;closePower();}
}

#include "usb.inc"
bool gameInput(const glass_point*pts,unsigned n){
    if(powerSheet||asleep||cable::sheet||runtime::gameMode()!=2)return false;
    auto app=runtime::front();
    if(!app||!app->contacts)return false;
    app->contacts(pts,n);return true;
}
bool blockInput(int x,int y){if(guard::sheet||charge::sheet||charge::skipTouch)return true;if(runtime::gameMode())return powerSheet||cable::sheet;
    return cable::sheet||powerSheet||asleep||(pop&&x>377&&y>245&&y<582);}
namespace bottom {
int64_t since=0;int ax,ay,from;bool consumed=false;
void track(int x,int y,bool eligible){
    if(!eligible){since=0;return;}
    if(!since||abs(x-ax)>11||abs(y-ay)>11){since=nowms();ax=x;ay=y;from=page;}
}
void tick(int64_t now){
    if(asleep||powerSheet||cable::sheet||dragging||from!=page){since=0;return;}
    if(!since)return;
    if(now-since<360){if(now-since>170&&swipe::pill)change(swipe::txt,"停留多任务");return;}
    since=0;consumed=true;swipe::hide();navlog("hold-tasks");
    if(page==INPUT)ime::close(false);
    pendingURL.clear();switcher();
}
}
namespace interactive {
int oldPage,oldGrid,oldUnder;

int distance(int dx,int dy){
    if(abs(mode)==1)return mode>0?-dx:dx;
    return mode>0?dy:-dy;
}
bool begin(int sy,int dx,int dy){
    if(!style::motion||dragging||asleep||page==INPUT||page==INBOX)return false;
    int which=0;
    if(sy<69&&page!=PANEL&&dy>=13&&dy>abs(dx))which=2;
    else if(page==PANEL&&sy<782&&dy<=-13&&-dy>abs(dx))which=-2;
    else if(page==HOME&&sy>=69&&sy<782&&abs(dx)>=14&&abs(dx)>abs(dy)){
        if(dx<0&&(appPage+1)*8<(int)order.size())which=1;
        if(dx>0&&appPage>0)which=-1;
    }
    if(!which||runtime::freeKB()<18432)return false;
    auto started=nowms();
    oldPage=page;oldGrid=appPage;oldUnder=under;
    mode=which;prepare=true;heldSince=0;bottom::since=0;swipe::hide();
    if(which==2)panel();
    else if(which==-2)openPage(under);
    else{appPage+=which;render();}
    prepare=false;
    trackSlide(distance(dx,dy));
    // The pointer may already be up by the next input poll.
    lv_refr_now(nullptr);
    if(qa)fprintf(stderr,"preview dir=%d ms=%lld\n",which,(long long)(nowms()-started));
    return true;
}
void end(int dx,int dy,bool cancel=false){
    int d=distance(dx,dy);
    bool commit=!cancel&&d>(abs(mode)==1?62:mode==2?60:66);
    trackSlide(d);releaseSlide(commit);
    if(commit){
        navlog(mode==2?"pull-panel":mode==-2?"lift-panel":"page-swipe");
        if(mode==-2&&page==RECORD&&!av::recording)err=av::message();
    }else{
        page=oldPage;under=oldUnder;appPage=oldGrid;navlog("gesture-cancel");restoring=true;render();restoring=false;
    }
    mode=0;
}
}
void touch(int x,int y,bool down){
    stand::input();
    if(down)energy::input();
    static int sx,sy,began;static bool held=false,adjust=false;static Hit h;
    static bool sliderLocked=false;
    charge::contact=down;
    if(charge::skipTouch||charge::sheet){
        held=false;heldSince=0;bottom::since=0;charge::skipTouch=down;
        if(down&&!asleep)charge::close();
        return;
    }
    if(interactive::mode){
        if(!down||asleep||powerSheet||cable::sheet){
            interactive::end(x-sx,y-sy,asleep||powerSheet||cable::sheet);held=false;
        }else trackSlide(interactive::distance(x-sx,y-sy));
        return;
    }
    if(!down)bottom::since=0;
    if(!held&&down)bottom::consumed=false;
    if(held&&bottom::consumed){if(!down)held=false;return;}
    if(asleep||powerSheet){single::cancel();heldSince=0;held=false;powerTouch(x,y,down);return;}
    if(guard::sheet){held=false;heldSince=0;bottom::since=0;guard::touch(x,y,down);return;}
    if(cable::sheet){single::cancel();held=false;heldSince=0;swipe::hide();cable::touch(x,y,down);return;}
    if(runtime::gameMode()){held=false;heldSince=0;bottom::since=0;swipe::hide();return;}
    if(!held&&!down)return;
    if(down&&!held){
        single::start();began=page;pressX=moveX=x;pressY=moveY=y;
        sx=x;sy=y;held=true;sliderLocked=false;h={};adjust=blockInput(x,y);
        if(adjust)h.slide=[](int,int y){setvol((502-y)*100/192);hud();};
        else for(auto i=hits.rbegin();i!=hits.rend();++i)if(x>=i->x&&x<i->x+i->w&&y>=i->y&&y<i->y+i->h){h=*i;break;}
    }
    if(down&&sx==x&&sy==y&&!heldSince&&!dragging&&page==HOME&&!adjust&&!h.slide&&(slot(x,y)>=0||(y>=264&&y<=381)))heldSince=nowms();
    moveX=x;moveY=y;
    if(dragging){
        if(!down){held=false;endMoving(x,y);return;}
        lv_obj_set_pos(ghost,x-49,y-49);return;
    }
    if(began!=page){bottom::since=0;swipe::hide();heldSince=0;if(!down)held=false;return;}
    if(!down||abs(x-sx)>16||abs(y-sy)>16)heldSince=0;
    if(down&&page==PANEL&&h.slide&&!adjust&&!sliderLocked&&sy<782){
        int dx=abs(x-sx),dy=abs(y-sy);
        if(dx<10&&dy<13)return;
        if(dy>dx&&y<sy)h.slide={};else sliderLocked=true;
    }
    if(!adjust&&!h.slide&&((page==VIEW&&single::pan(sx,sy,x,y,down))||(page==PLAY&&single::movie(sx,sy,x,y,down)))){
        if(!down)held=false;bottom::since=0;swipe::hide();return;
    }
    if(down&&!h.slide&&!adjust&&interactive::begin(sy,x-sx,y-sy))return;
    if(page==INBOX&&!adjust&&!h.slide){
        if(!down&&strip.active())change(inbox::help,inbox::hint);
        if(inbox::swipeRow(sx,sy,x-sx,y-sy,down)){
            if(!down)held=false;
            return;
        }
    }
    bottom::track(x,y,down&&!h.slide&&sy>=782&&sy-y>65&&sy-y>abs(x-sx));
    if(h.slide&&down)h.slide(x,y);else if(down)swipe::update(sx,sy,x-sx,y-sy);else swipe::finish();
    if(down)return;
    held=false;int dx=x-sx,dy=y-sy;
    if(h.slide){h.slide(x,y);if(page==PLAY&&!adjust)av::seek(playingMovie&&landscape?clamp((landscape==90?y-22:832-y)-190,0,501)*av::duration/501:(x-36)*av::duration/408);return;}
    if(sy<69&&dy>60){panel();return;}
    if(sy>=782&&dy<-65&&-dy>abs(dx)){
        navlog("swipe-home");journal::add("swipe",journal::source());if(page==INPUT)ime::close(false);home();return;
    }
    if(page==PANEL&&dy<-66){backTo();return;}
    if(abs(dx)>62&&abs(dx)>abs(dy)){
        if(page==HOME){int next=appPage+(dx<0?1:-1);if(next>=0&&next*8<int(order.size())){appPage=next;render();}}
        else if((sx<36&&dx>0)||(sx>443&&dx<0)){
            navlog("side-swipe");auto origin=journal::source();backTo();
            journal::add(page==HOME?"side":"back",origin);
        }
        else if(page==VIEW)stepFile(dx<0?1:-1);
        return;
    }

    if(abs(dx)<27&&abs(dy)<27){if(h.tap){auto fn=h.tap;fn();}else if(sy<50)panel();}
}
namespace stand {
bool available(){
    return exists(string(APPS)+"/glass.mira/assets/pet.bin")&&exists(string(APPS)+"/glass.mira/app.so");
}
bool setMode(bool enter){
    auto c=runtime::front();
    if(!c||!c->started||c->id!="glass.mira")return false;
    auto f=(int(*)(int))dlsym(c->lib,"glass_stand_v1");
    return f&&f(enter?1:0);
}
void start(bool timed){
    input();
    if(!available()||shop::locked("glass.mira"))return;
    runApp("glass.mira");
    automatic=setMode(true)&&timed;
    if(qa)fprintf(stderr,"stand start timed=%d auto=%d\n",timed,automatic);
}
void tick(int64_t now){
    static int lastPower=-1;
    if(lastPower!=charge::source.stable){lastPower=charge::source.stable;idle=now;}
    if(asleep||guard::sheet||shutting||pwrHeld||powerSheet||cable::sheet||charge::sheet||
        charge::contact||dragging||editing||slideActive()){idle=now;return;}
    if(automatic&&charge::source.stable==0&&page==APP){
        automatic=false;
        if(setMode(false))home();
        return;
    }
    if(page!=HOME||av::recording){idle=now;return;}
    int64_t elapsed=now-idle;
    if(elapsed<1000LL*min(delay?delay:3600,desktop?desktop:3600))return;
    if(delay&&charge::source.stable==1&&available()&&!shop::locked("glass.mira")){
        if(elapsed>=delay*1000LL)start(true);
    }else if(desktop&&elapsed>=desktop*1000LL){
        if(qa)fprintf(stderr,"desktop timeout %lld\n",(long long)elapsed);
        sleepScreen(true);
    }
}
}
void systemTick(){
    int64_t t=nowms();
    if(interactive::mode){
        energy::tick(t);
        if(asleep||powerSheet||cable::sheet||!slideActive())interactive::end(0,0,true);
        else if(pwrHeld&&!pwrLong&&t-pwrStart>=1000){interactive::end(0,0,true);pwrLong=true;showPower();}
        else return;
    }
    songs::tick();runtime::tick(t);energy::tick(t);
    if(!asleep&&!powerSheet&&!guard::sheet&&!cable::sheet)strip.tick();
    if(!pendingURL.empty()&&page==APP&&!asleep&&!guard::sheet&&!powerSheet){
        dm::clear();dm::cid=pendingCid;av::speed=100;
        remote=playingMovie=true;landscape=0;overlay=true;frame=Bitmap{};
        runtime::owner=leaf(appdir);av::start(pendingURL,true);pendingURL.clear();openPage(PLAY);
    }
    charge::animate(t);
    cable::tick(t);packages::tick();shop::tick();browser::tick();if(asleep||powerSheet)swipe::hide();
    stand::tick(t);
    if(pwrHeld&&!pwrLong&&t-pwrStart>=1000){pwrLong=true;showPower();}
    if(guard::sheet&&!powerSheet){
        if(pop)guard::touched=t;
        guard::update(t);
        if(guard::timeout&&!pwrHeld&&t-guard::touched>=guard::timeout*1000LL){
            if(qa)fprintf(stderr,"lock timeout\n");
            sleepScreen(true);
        }
    }
    if(ime::requested){ime::requested=false;openPage(INPUT);}
    bottom::tick(t);
    if(heldSince&&t-heldSince>=520)startMoving();
    if(dragging){
        static int64_t lastSwitch;
        if(t-lastSwitch>670&&((moveX<10&&appPage>0)||(moveX>469&&(appPage+1)*8<(int)order.size()))){
            appPage+=moveX<10?-1:1;lastSwitch=t;render();
        }
    }
    if(wifi::poll()){ssid.clear();tickAt=0;if(page==NET){if(strip.active())wifiScroll=strip.position();render();}}
    if(pop&&t>until){lv_obj_delete(pop);pop=nullptr;}
    standby::tick(t);
    if(!asleep&&t>tickAt){
        static bool cardSeen=mounted();bool hasCard=mounted();
        if(cardSeen!=hasCard){cardSeen=hasCard;inbox::post("存储空间",hasCard?"TF 卡已挂载":"TF 卡已移除","files");}
        static int installed=-1;
        if((page==BROWSE||page==FILEOPS)&&browser::card!=mounted())browser::start();
        if(page==STORE&&shop::job<=0&&shop::card!=mounted()){
            shop::stage=0;shop::request("list");render();
        }
        if(page==HOME){
            static bool wasMounted=mounted();
            bool sd=mounted();int n=apps().size();
            if(sd!=wasMounted){scan();wasMounted=sd;render();}
            else if(installed>=0&&installed!=n)render();installed=n;
        }
        int n=av::master();if(n>=0&&volume!=n){volume=n;width(volFill,n*344/100);change(volTxt,to_string(n)+"%");}
        if((page==PANEL&&playIcon&&!av::active)||(page==HOME&&widget&&playIcon&&!av::active))render();
        status();widgetInfo();if(memlabel)change(memlabel,memoryInfo());tickAt=t+1800;
    }
    if(alarmAt){
        remaining=max(0,int((alarmAt-t+999)/1000));change(timerTxt,stamp(remaining));
        if(t>=alarmAt){inbox::post("计时器","倒计时已结束","timer",0xffb340);alarmAt=0;if(page==TIMER)render();
            Obj banner=block(38,58,404,76,28,INK,248,lv_layer_top());label(0,0,404,76,"计时结束",24,WHITE,1,banner);lv_obj_delete_delayed(banner,5000);}
    }
    if(asleep||guard::sheet)return;
    if(page==INBOX&&inbox::unread&&!strip.moving())render();
    if(!single::mode&&page==PLAY&&playingMovie&&landscape&&overlay&&t>hideAt&&av::active&&!av::paused&&!av::busy){overlay=false;render();}
    if(page==PLAY&&playingMovie&&landscape&&!overlay&&!av::active){overlay=true;render();}
    if(frameObj&&av::frame(frame)){
        if(landscape!=av::frameAngle){overlay=landscape!=0;landscape=av::frameAngle;hideAt=t+2800;render();}
        if(remote)dm::paint(frame,av::frameMs,landscape);
        if(qa){
            static int key=-1;
            int nextKey=av::speed*100+int(overlay)*10+int(remote&&dm::enabled);
            if(key!=nextKey){
                key=nextKey;
                fprintf(stderr,"layer overlay=%d dm=%d speed=%d time=%lld\n",int(overlay),int(remote&&dm::enabled),int(av::speed),(long long)t);
            }
        }
        av::pendingFrame=av::frames.load();
        if(!slideActive()&&landscape&&!overlay&&lv_obj_get_child_count(lv_layer_top())==0&&lv_image_get_src(frameObj)==&frame.d){
            presentMovie(frame);
        }else{src(frameObj,frame);lv_obj_set_pos(frameObj,240-frame.d.header.w/2,(landscape?427:369)-frame.d.header.h/2);lv_obj_invalidate(frameObj);}
    }
    static int64_t next=0;
    if(t<next&&!refreshing)return;next=t+100;
    if(page==PLAY||((page==HOME||page==PANEL)&&playIcon)){
        bool ok=page==PLAY||runtime::audible()||(!track.empty()&&track==av::path);
        bool running=ok&&av::active&&!av::paused;static bool old;
        static int wasElapsed=-1,wasDuration=-1;
        bool repaint=running!=old||refreshing||wasElapsed!=av::elapsed||wasDuration!=av::duration;
        if(running!=old||refreshing){if(playIcon)src(playIcon,tex(running?"pause":"play"));old=running;}
        int d=av::duration,n=av::elapsed;
        width(progress,(ok&&d)?clamp(n,0,d)*(page!=PLAY?291:playingMovie&&landscape?501:408)/d:0);
        change(elapsedText,stamp(n));change(durationText,d?stamp(d):"--:--");
        if(timeline&&repaint){timeline->update();wasElapsed=n;wasDuration=d;}
        if(dmLabel&&dmTitle()!=lv_label_get_text(dmLabel)){change(dmLabel,dmTitle());controlsCache[1]->update();}
        if(page==PLAY)change(notice,(remote&&!landscape?av::quality()+"  ":"")+(av::message().empty()?(av::busy?"打开中":!av::active?"播放结束":av::paused?"已暂停" :"正在播放"):av::message()));
    }
    if(page==RECORD){
        if(wasRec&&!av::recording){err=av::message();render();return;}
        if(av::recording){
            change(recTime,stamp(av::elapsed));memmove(sound,sound+1,38*sizeof(int));sound[38]=min(164,int(1.8*sqrt(double(av::level))));
            for(int i=0;i<39;i++){int n=max(5,sound[i]);lv_obj_set_height(bars[i],n);lv_obj_set_y(bars[i],430-n/2);}
        }
    }
    refreshing=false;
}
#include "touch-test.inc"
int main(int argc,char**argv){
    if(argc==4&&string(argv[1])=="--publish"){
        string stage=argv[2],dst=argv[3];
        if(stage.size()!=23||stage.substr(0,7)!=".stage-"||stage.find_first_not_of("0123456789abcdef",7)!=string::npos||
           dst.empty()||dst[0]=='.'||dst.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-")!=string::npos)return 2;
        if(chdir(APPS)||!exists(stage+"/app.so")||read1(stage+"/abi")!="1")return 3;
        if(syscall(SYS_renameat2,AT_FDCWD,stage.c_str(),AT_FDCWD,dst.c_str(),exists(dst)?2:1)){perror("publish");return 4;}
        return 0;
    }
    setenv("TZ","CST-8",1);tzset();string id;
    for(int i=1;i<argc;i++){if(string(argv[i])=="--qa")qa=true;else if(string(argv[i])=="--app"&&i+1<argc)id=argv[++i];}
    bool wasBlank=read1(blankPath)=="4";
    int restore=wasBlank?primeBacklight():0;
    navlog("start");
    if(!displayInit()){perror("display");return 2;}
    if(wasBlank)unblankBacklight(restore);
    root=lv_screen_active();lv_obj_remove_style_all(root);lv_obj_remove_flag(root,LV_OBJ_FLAG_SCROLLABLE);lv_obj_set_style_bg_opa(root,255,0);
    if(argc==2&&string(argv[1])=="--touch-map")return checkPanel(true);
    if(argc==2&&string(argv[1])=="--touch-check")return checkPanel(false,true);
    if(argc==2&&string(argv[1])=="--touch-test")return checkPanel();
    int v=av::master();if(v>=0)volume=v;
    bright=dimming::percent(atoi(read1(BL).c_str()),dimming::currentWhite());
    dimming::setWhite(dimming::white(bright));
    if(!id.empty()){for(auto&a:apps())if(a==id){appdir=string(APPS)+"/"+a;appname=read1(appdir+"/name");page=APP;}}
    av::orientation=clamp(atoi(read1("/userdata/.glass-orientation").c_str()),0,3);
    energy::restore();indicator::writeColor(0);
    style::load();guard::load();charge::enabled=read1(charge::prefs())!="0";if(page==HOME)scan();else remember(id);
    stand::load();
    render();
    // Mark before launch, so a failed plugin cannot loop through glass-watch.
    const char* marker=qa?"/run/glass-booted.qa":"/run/glass-booted";
    if(id.empty()&&!exists(marker)){
        write1(marker,"1");
        if(stand::startup&&exists(marker))stand::start(false);
    }
    while(!quit){
        inputs();systemTick();lv_timer_handler();slideTick();capture();
        if(asleep){
            auto now=nowms();
            int64_t due=min(energy::probeAt,energy::nextSample);
            if(alarmAt)due=min(due,alarmAt);
            if(pwrHeld&&!pwrLong)due=min(due,pwrStart+1000);
            int limit=standby::background||wireless>0||pwrHeld?120:1000;
            if(charge::sheet)limit=style::motion?15:100;
            waitKeys(int(clamp<int64_t>(due-now,5,limit)));
        }else usleep(runtime::gameMode()==2?2800:playingMovie?2900:slideActive()?3800:av::active?6500:12500);
    }
    energy::restore();indicator::release();av::stop();displayClose();
    wifi::cancel();
    if(!launch.empty())navlog("switch-app-exec");else if(restartHome)navlog("close-app-exec");else navlog("shutdown");
    if(!launch.empty())execl("/usr/bin/glassdesk","glassdesk","--app",launch.c_str(),qa?"--qa":nullptr,nullptr);
    if(restartHome)execl("/usr/bin/glassdesk","glassdesk",qa?"--qa":nullptr,nullptr);
    return 0;
}
