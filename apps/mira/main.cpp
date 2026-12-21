#include "glass.h"
#include "api.hpp"
#include "portrait.hpp"
#include "role.hpp"
#include <mutex>
#include <thread>
#include <deque>
#include <ctime>
#include <fstream>

namespace {
using namespace std;
using O=lv_obj_t*;
const glass_host* H;
api::Config config;
api::Turns turns;
string path,notice,caption,question;
roles::Profile role;
const char* services[]={"语音识别","对话模型","语音合成"};
Portrait model;
lv_image_dsc_t bitmap{};
lv_timer_t *timer;
O picture,badge,subtitle,who,speakBtn,speakLabel,subBox,bar[5];
enum Page{HOME,SETTINGS,HISTORY,PET};
Page page=HOME;
int tab=1,editing;
bool redraw=false,holding=false,discard=false,local=false;
int64_t preview=0,started=0,until=0;
int meter=0,lip=0;
int64_t lipAt=0;
enum Phase{IDLE,RECORD,ASR,CHAT,TTS,PLAY};
Phase phase=IDLE;
const char* phases[]={"在线对话","正在听","识别中","思考中","合成中","说话中"};
constexpr int white=0xfffaff,soft=0xbab9db;
int lavender=0xd0c2ff,dark=0x191831,panel=0x2b294b;
enum Action{SET=1,LOG,CLOSE,TEXT,TOUCH,HOLD,CLEAR,TRIAL,SPOKEN,FORMAT,URL,MODEL,KEY,VOICE,ERASE,MINIMIZE,ORB,TAB0=20};
struct Event{Phase p;string in,out,note;};
mutex lockq;
deque<Event> events;
thread *job=nullptr;
void joinJob(){
    if(job){job->join();delete job;job=nullptr;}
}
atomic<bool> busy{false};
void send(Phase p,string in="",string out="",string note=""){
    lock_guard<mutex> g(lockq);events.push_back({p,move(in),move(out),move(note)});
}
void run(string q,bool trial,api::Config cfg,api::Turns history){
    string step="录音";
    try{
        if(q.empty()){
            string wav=sound::record();
            sound::check();
            if(trial){
                step="回放";send(PLAY);sound::play(wav);
            }else{
                step="识别";send(ASR);q=api::transcribe(cfg,wav);
            }
        }
        if(!trial){
            sound::check();step="对话";send(CHAT,q);
            string reply=api::chat(cfg,history,q,role.prompt);
            bool aloud=cfg.spoken&&!cfg.svc[2].key.empty();
            send(aloud?TTS:CHAT,q,reply);
            if(aloud){
                if(!role.voice.empty()&&(!api::nativeVoice(cfg.svc[2])||role.voice=="stella"||role.voice=="tide"))cfg.voice=role.voice;
                sound::check();step="合成";string audio=api::speech(cfg,reply);
                sound::check();step="播放";send(PLAY);sound::play(audio,cfg.pcm);
            }
        }
        send(IDLE,"","",trial?"本地试听结束，录音已释放":"");
    }catch(const string&s){send(IDLE,"","",sound::cancel?"已停止":step+" · "+s);}
    catch(...){send(IDLE,"","","处理失败，请稍后再试");}
    busy=false;
}
void hint(string s){notice=s;until=sound::now()+4200;}
void stop(){sound::cancel=true;holding=false;}
void launch(string q){
    if(busy||phase!=IDLE)return;
    if(!local&&config.svc[1].key.empty()){hint("请在设置中填写对话密钥");return;}
    if(!local&&q.empty()&&config.svc[0].key.empty()){hint("请先配置语音识别，或使用文字");return;}
    joinJob();
    notice.clear();preview=0;
    sound::cancel=false;sound::finish=false;sound::recordMs=0;
    holding=q.empty();discard=false;
    phase=holding?RECORD:CHAT;
    busy=true;
    try{job=new thread(run,q,local,config,turns);}
    catch(...){busy=false;phase=IDLE;holding=false;hint("无法启动对话");}
}
void handle(lv_event_t*e);
O box(O parent,int x,int y,int w,int h,int c,int rad,int cmd=0,int opa=255){
    O o=lv_obj_create(parent);lv_obj_remove_style_all(o);
    lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
    lv_obj_set_style_bg_color(o,lv_color_hex(c),0);lv_obj_set_style_bg_opa(o,opa,0);
    lv_obj_set_style_radius(o,rad,0);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);
    if(cmd){
        lv_obj_add_flag(o,LV_OBJ_FLAG_CLICKABLE);
        bool follow=cmd==HOLD||cmd==TOUCH||cmd==ORB;
        lv_obj_add_event_cb(o,handle,follow?LV_EVENT_ALL:LV_EVENT_CLICKED,(void*)(intptr_t)cmd);
        if(follow)lv_obj_add_flag(o,LV_OBJ_FLAG_PRESS_LOCK);
        if(cmd!=TOUCH&&cmd!=ORB)lv_obj_set_style_bg_opa(o,175,LV_STATE_PRESSED);
    }else lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);
    return o;
}
O label(O parent,int x,int y,int w,string text,int px,int color=white,bool center=false,int lines=1){
    auto o=lv_label_create(parent);lv_obj_remove_style_all(o);
    lv_obj_set_style_text_font(o,H->font(px),0);lv_obj_set_style_text_color(o,lv_color_hex(color),0);
    lv_obj_set_style_text_align(o,center?LV_TEXT_ALIGN_CENTER:LV_TEXT_ALIGN_LEFT,0);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);lv_obj_set_pos(o,x,y);
    lv_obj_set_width(o,w);
    if(lines){
        lv_label_set_long_mode(o,LV_LABEL_LONG_DOT);
        lv_obj_set_height(o,H->font(px)->line_height*lines+2);
    }else lv_obj_set_height(o,LV_SIZE_CONTENT);
    lv_label_set_text(o,text.c_str());return o;
}
O pill(O parent,int x,int y,int w,int h,string s,int cmd,int c=panel,int fg=white,int px=19){
    auto o=box(parent,x,y,w,h,c,h/2,cmd);
    auto t=label(o,0,0,w,s,px,fg,true);lv_obj_center(t);return t;
}
void change(O o,const string&s){if(s!=lv_label_get_text(o))lv_label_set_text(o,s.c_str());}
void go(Page p);
#include "companion.hpp"
void editDone(const char*value){
    if(!value)return;
    string v=value;
    if(editing==TEXT){if(v.find_first_not_of(" \t\r\n")!=string::npos)launch(v);return;}
    auto copy=config;auto&s=copy.svc[tab];string result="已保存";
    try{
        if(!api::valid(v))throw string("输入不能为空或含空格");
        switch(editing){
        case URL:
            if(!api::urlOK(v))throw string("请输入完整 HTTPS 地址");
            if(s.url!=v){s.url=v;s.key.clear();result="地址已更换，请重新填写密钥";}
            break;
        case MODEL:s.model=v;break;
        case KEY:s.key=v;break;
        case VOICE:copy.voice=v;break;
        }
        api::save(copy,path);config=copy;notice=result;
    }catch(const string&err){notice=err;}
    redraw=true;
}
void go(Page p){pet::reset();page=p;redraw=true;notice.clear();}
void handle(lv_event_t*e){
    int cmd=(intptr_t)lv_event_get_user_data(e);
    auto ev=lv_event_get_code(e);
    if(redraw)return;
    if(cmd==TOUCH||cmd==ORB){pet::interact(e,cmd==ORB);return;}
    if(ev==LV_EVENT_PRESSED||ev==LV_EVENT_CLICKED)pet::idle=sound::now();
    if(cmd==HOLD){
        if(ev==LV_EVENT_PRESSED){
            if(phase!=IDLE){stop();return;}
            launch("");
        }else if(holding){
            if(ev==LV_EVENT_PRESS_LOST){stop();return;}
            if(ev!=LV_EVENT_RELEASED&&ev!=LV_EVENT_PRESSING)return;
            lv_point_t pt{};auto in=lv_indev_active();if(in)lv_indev_get_point(in,&pt);
            if(in)discard=pt.y<122+549;
            if(ev==LV_EVENT_RELEASED){
                holding=false;
                if(discard)stop();else sound::finish=true;
            }
        }
        return;
    }
    if(phase!=IDLE||busy){hint("先点下方按钮停止当前对话");return;}
    if(cmd==MINIMIZE){local=false;go(PET);return;}
    auto&s=config.svc[tab];
    if(cmd>=TAB0){tab=cmd-TAB0;go(SETTINGS);return;}
    if(cmd==SET){go(SETTINGS);return;}
    if(cmd==LOG){go(HISTORY);return;}
    if(cmd==CLOSE){go(HOME);return;}
    if(cmd==TRIAL){local=!local;go(HOME);return;}
    if(cmd==CLEAR){turns.clear();question.clear();caption=role.greeting;go(HOME);return;}
    if(cmd==TEXT&&local){local=false;go(HOME);return;}
    if(cmd==TEXT&&config.svc[1].key.empty()){tab=1;go(SETTINGS);return;}
    if(cmd==SPOKEN||cmd==FORMAT||cmd==ERASE){
        auto c=config;
        if(cmd==SPOKEN)c.spoken=!c.spoken;
        if(cmd==FORMAT)c.pcm=!c.pcm;
        if(cmd==ERASE)c.svc[tab].key.clear();
        try{api::save(c,path);config=c;notice="已保存";}catch(const string&err){notice=err;}
        redraw=true;return;
    }
    editing=cmd;
    string v=cmd==URL?s.url:cmd==MODEL?s.model:cmd==VOICE?config.voice:"";
    H->input(v.c_str(),cmd==KEY,editDone);
}
void scrollable(O o){
    lv_obj_add_flag(o,LV_OBJ_FLAG_SCROLLABLE);lv_obj_add_flag(o,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(o,LV_DIR_VER);
    lv_obj_set_scrollbar_mode(o,LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(o,lv_color_hex(soft),LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(o,140,LV_PART_SCROLLBAR);
    lv_obj_set_style_width(o,3,LV_PART_SCROLLBAR);
}
void home(O root){
    picture=lv_image_create(root);lv_image_set_src(picture,&bitmap);lv_obj_set_pos(picture,0,0);
    box(root,0,0,480,page==PET?675:405,0,0,TOUCH,0);
    pet::decorations(root);
    if(page==PET){pet::stand(root);return;}
    auto chip=box(root,22,12,115,42,dark,21,0,215);
    box(chip,13,16,10,10,0x80f4d3,5);
    badge=label(chip,27,8,80,"待配置",17,white,true);
    pill(root,369,12,90,42,"设置",SET,0x35335e);
    auto info=box(root,0,405,480,270,dark,29,0,245);
    who=label(info,25,16,170,role.name,20,lavender);
    pill(info,210,9,105,44,role.button,MINIMIZE,pet::blend(panel,lavender,.2f),white,17);
    pill(info,323,9,132,44,"对话记录",LOG,panel,white,17);
    subBox=box(info,24,57,432,112,dark,0,0,0);scrollable(subBox);
    lv_obj_add_event_cb(subBox,[](lv_event_t*){pet::idle=sound::now();},LV_EVENT_PRESSING,nullptr);
    subtitle=label(subBox,0,0,421,"",21,white,false,0);
    lv_obj_set_style_text_line_space(subtitle,2,0);
    pill(info,23,182,99,65,local?"返回":"文字",TEXT,panel,white,20);
    speakBtn=box(info,134,182,322,65,lavender,33,HOLD);
    for(int i=0;i<5;i++)bar[i]=box(speakBtn,29+i*7,25,4,15,0x393056,2);
    speakLabel=label(speakBtn,65,16,236,"按住说话",21,dark,true);
}
void settings(O root){
    label(root,26,20,300,"接口设置",28);
    pill(root,362,14,94,52,"完成",CLOSE,lavender,dark);
    for(int i=0;i<3;i++)pill(root,20+149*i,87,141,52,services[i],TAB0+i,i==tab?lavender:panel,i==tab?dark:white,18);
    auto&s=config.svc[tab];
    auto row=[&](int y,string title,string detail,int cmd){
        auto c=box(root,23,y,434,76,panel,18,cmd);
        label(c,18,7,390,title,16,soft);
        label(c,18,34,397,detail,19);
    };
    row(157,"完整接口地址 · HTTPS",s.url,URL);
    if(api::nativeVoice(s))row(241,"语音引擎 · 自动选择",tab==0?"DeepSeek ASR":"DeepSeek TTS",0);
    else row(241,"模型",s.model,MODEL);
    row(325,"API 密钥",s.key.empty()?"点击填写":"已保存 · 点击替换",KEY);
    if(!s.key.empty())pill(root,344,339,98,48,"移除",ERASE,0x55344d,0xffc9d8,17);
    if(tab==2){
        row(409,"音色",config.voice,VOICE);
        pill(root,23,498,209,54,config.pcm?"格式 · PCM":"格式 · WAV",FORMAT);
        pill(root,248,498,209,54,config.spoken?"朗读 · 开":"朗读 · 关",SPOKEN);
    }else{
        label(root,30,424,420,tab==0?"松手后发送录音，向上滑动取消。每次最长 20 秒。":"最近 6 轮对话仅保存在内存中。未配置语音合成时，只显示文字。",18,soft,false,3);
        pill(root,23,502,434,54,"本地录音试听 · 不联网",TRIAL);
    }
    label(root,25,580,430,notice.empty()?"三个接口独立保存，修改地址会清除对应密钥。":notice,17,lavender,true,2);
}
void history(O root){
    label(root,26,20,215,"对话记录",27);
    pill(root,254,14,95,52,"清空",CLEAR,panel,0xffbfd9);
    pill(root,359,14,98,52,"完成",CLOSE,lavender,dark);
    auto list=box(root,18,88,444,549,dark,0);scrollable(list);
    int y=0;
    auto line=[&](string title,const string&msg,int col){
        label(list,11,y,400,title,16,col);y+=29;
        auto o=label(list,11,y,415,msg,20,white,false,0);
        lv_obj_update_layout(o);y+=lv_obj_get_height(o)+24;
    };
    if(turns.empty())line("暂无对话","在主界面按住说话，或使用文字输入。",soft);
    for(auto&t:turns){line("你",t.first,0x90e7d2);line(role.name,t.second,lavender);}
    lv_obj_update_layout(list);lv_obj_scroll_to_y(list,y,LV_ANIM_OFF);
}
void build(){
    redraw=false;lv_obj_clean(H->root);
    auto root=box(H->root,0,0,480,675,dark,27);
    lv_obj_set_style_clip_corner(root,true,0);
    model.enable(page==HOME||page==PET);
    if(page==HOME||page==PET)home(root);
    else if(page==SETTINGS)settings(root);
    else history(root);
}
void tick(lv_timer_t*){
    auto now=sound::now();
    if(job&&!busy)joinJob();
    {
        lock_guard<mutex> g(lockq);
        for(auto&e:events){
            phase=e.p;
            if(phase==IDLE){holding=false;if(!e.note.empty())hint(e.note);}
            if(!e.in.empty())question=e.in;
            if(!e.out.empty()){
                caption=e.out;
                turns.emplace_back(e.in,e.out);
                if(turns.size()>6)turns.erase(turns.begin());
                question.clear();
            }
        }
        events.clear();
    }
    if(redraw)build();
    if(page!=HOME&&page!=PET)return;
    if(phase!=IDLE||holding||busy||local||pet::stroking)pet::idle=now;
    if(page==HOME&&now-pet::idle>role.collapse*1000LL){go(PET);return;}
    pet::overlay(now);
    int dt=(now-started)%6000,pose=dt*Portrait::poses/6000;
    int eye=0,mouth=0;
    auto blink=[](int d){return d>=0&&d<240?(d>=55&&d<175?2:1):0;};
    eye=max(blink(dt-1360),blink(dt-4960));
    int delta=preview?int(now-preview):9999;
    if(phase==PLAY){
        int goal=sound::level;
        meter=max(goal,meter);
        // Envelope timing stays independent of the faster rendering timer.
        if(now>=lipAt){
            int target=(meter>85)+(meter>460)+(meter>1250)+(meter>2900);
            lip=clamp(target,max(0,lip-2),min(4,lip+2));
            meter=0;lipAt=now+42;
        }
        mouth=lip;
    }else if(phase==IDLE&&delta<1550){
        eye=blink(delta);
        const int lip[]={0,1,2,4,2,1,0,1,3,4,2,1,0,0,0,0};
        mouth=lip[delta/100];
    }else {meter=lip=0;lipAt=0;}
    if(!pet::pat(now)&&model.paint(pose,eye,mouth))lv_obj_invalidate(picture);
    if(page==PET)return;
    string state=local&&phase==IDLE?"本地试听":phase==IDLE&&config.svc[1].key.empty()?"待配置":phases[phase];
    change(badge,state);
    string title=local?"本地试听":phase==CHAT&&!question.empty()?"你":role.name;
    string msg=local?"按住录音，松开后听自己的声音。声音只在本机内存中处理。":caption;
    if(!local&&!question.empty()&&phase!=RECORD&&phase!=ASR){title="你";msg=question;}
    if(!local&&phase==IDLE&&turns.empty()&&question.empty()&&config.svc[1].key.empty())
        msg="点右上角设置，分别填写三个接口。也可以先试试本地录音。";
    if(now<until&&!notice.empty()){title="提示";msg=notice;}
    change(who,title);
    if(msg!=lv_label_get_text(subtitle)){change(subtitle,msg);lv_obj_scroll_to_y(subBox,0,LV_ANIM_OFF);}
    string action=phase==IDLE?(local?"按住试听":role.hold):"点击停止";
    if(holding)action=discard?"松手取消":"松开发送  "+to_string(sound::recordMs/1000)+"s";
    if(local&&holding&&!discard)action="松手播放";
    change(speakLabel,action);
    int c=holding?(discard?0xffa7b4:0x88e4ce):lavender;
    if(lv_color_to_u32(lv_obj_get_style_bg_color(speakBtn,0))!=lv_color_to_u32(lv_color_hex(c)))
        lv_obj_set_style_bg_color(speakBtn,lv_color_hex(c),0);
    for(int k=0;k<5;k++){
        int h=9+(2-abs(k-2))*6;
        if(phase==RECORD||phase==PLAY)h=7+min(29,int(sound::level.load())/(115+((dt/80+k)%5)*62));
        lv_obj_set_height(bar[k],h);lv_obj_set_y(bar[k],(65-h)/2);
    }
}
}
extern "C" int glass_app_v1(const glass_host*h){
    if(!h||h->abi!=1||h->size<offsetof(glass_host,account)+sizeof(h->account)||!h->account||!h->input)return -1;
    H=h;path=string(h->account)+"/config.json";
    config=api::load(path);started=sound::now();
    pet::reset();
    string base=string(h->data)+"/Pet";
    auto candidates=roles::candidates(base);
    bool present=!candidates.empty()||!access((base+"/idle.bin").c_str(),R_OK);
    pet::custom=false;
    if(present){
        ifstream mem("/proc/meminfo");string key,unit;int kb=0;
        while(mem>>key>>kb>>unit)if(key=="MemAvailable:")break;
        if(key=="MemAvailable:"&&kb>37500){
            for(const auto&dir:candidates){
                try{
                    if(!roles::parse(dir+"/role.json",role))continue;
                    if(model.openRig(dir+"/idle.bin",true)){pet::custom=true;break;}
                }catch(...){model.clear();}
            }
        }
    }
    if(!pet::custom&&(!roles::parse(string(h->assets)+"/yachiyo.json",role)||
        !model.openRig(string(h->assets)+"/yachiyo.bin"))){model.clear();return -1;}
    caption=role.greeting;lavender=role.accent;dark=role.background;panel=role.panel;
    pet::intro=pet::custom?"已加载 · "+role.name:present?"外置包不可用，使用月见八千代":"未找到外置角色，使用月见八千代";
    pet::introUntil=sound::now()+3200;
    bitmap.header.magic=LV_IMAGE_HEADER_MAGIC;bitmap.header.cf=LV_COLOR_FORMAT_XRGB8888;
    bitmap.header.w=480;bitmap.header.h=440;bitmap.header.stride=1920;
    bitmap.data_size=model.pixels.size()*4;bitmap.data=(const uint8_t*)model.pixels.data();
    page=HOME;phase=IDLE;local=false;notice.clear();question.clear();
    build();tick(nullptr);timer=lv_timer_create(tick,11,nullptr);
    return 0;
}
extern "C" int glass_back_v1(){
    if(page!=HOME){go(HOME);return 1;}
    if(local){stop();local=false;go(HOME);return 1;}
    stop();return 0;
}
extern "C" void glass_state_v1(int state){
    pet::reset();
    model.enable(state==GLASS_FOREGROUND&&(page==HOME||page==PET));
    if(state==GLASS_FOREGROUND)lv_timer_resume(timer);
    else{stop();lv_timer_pause(timer);}
}
extern "C" int glass_stand_v1(int enter){
    if(enter){if(phase!=IDLE||busy)return 0;local=false;go(PET);return 1;}
    return page==PET?1:0;
}
extern "C" int glass_release_v1(){
    stop();if(busy)return 0;
    joinJob();
    lv_timer_delete(timer);timer=nullptr;
    lv_obj_clean(H->root);model.clear();events.clear();turns.clear();config={};H=nullptr;
    pet::sky={};pet::spark={};pet::orb={};role={};
    return 1;
}
