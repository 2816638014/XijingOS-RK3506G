#pragma once
#include "api.hpp"
#include <dirent.h>
#include <fstream>
#include <ctime>
#include <algorithm>
#include <cctype>

namespace roles {
using namespace std;
struct Profile {
    string name,prompt,greeting,voice,button,hold;
    vector<string> pat,face,body,idle;
    int accent,background,panel,horizon,heart,collapse;
    bool clock,date;
};
inline int color(cJSON*p,const char*k,int def){
    auto s=api::value(p,k);
    if(s.size()!=7||s[0]!='#'||s.find_first_not_of("0123456789abcdefABCDEF",1)!=string::npos)return def;
    return int(strtoul(s.c_str()+1,nullptr,16));
}
inline string text(cJSON*p,const char*k,size_t maxlen,const string&def=""){
    auto v=api::value(p,k);
    return v.empty()||v.size()>maxlen?def:v;
}
inline vector<string> lines(cJSON*p,const char*k,string def){
    vector<string> arr;auto node=api::field(p,k);
    if(cJSON_IsArray(node))for(auto item=node->child;item&&arr.size()<24;item=item->next){
        if(cJSON_IsString(item)&&item->valuestring[0]&&strlen(item->valuestring)<=150)arr.emplace_back(item->valuestring);
    }
    if(arr.empty())arr.emplace_back(def);
    return arr;
}
inline bool parse(const string&path,Profile&out){
    int fd=open(path.c_str(),O_NOFOLLOW|O_RDONLY|O_NONBLOCK|O_CLOEXEC);
    if(fd<0)return false;
    struct stat st{};
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<2||st.st_size>24576){close(fd);return false;}
    string raw(st.st_size,'\0');ssize_t got=read(fd,raw.data(),raw.size());close(fd);
    if(got!=ssize_t(raw.size()))return false;
    auto j=api::obj(cJSON_ParseWithOpts(raw.c_str(),nullptr,true));
    auto p=j.get();auto v=api::field(p,"version");
    if(!cJSON_IsNumber(v)||v->valueint!=1)return false;
    Profile r{};
    r.name=text(p,"name",36);r.prompt=text(p,"prompt",8192);
    if(r.name.empty()||r.prompt.empty())return false;
    time_t now=time(nullptr);tm l{};localtime_r(&now,&l);
    r.greeting=text(p,"greeting",480,"你好，我是"+r.name+"。");
    if(l.tm_hour>=5&&l.tm_hour<11)r.greeting=text(p,"morning",480,r.greeting);
    if(l.tm_hour>=18||l.tm_hour<5)r.greeting=text(p,"evening",480,r.greeting);
    r.pat=lines(p,"pat","嗯，好舒服。");r.face=lines(p,"face","我在哦。");
    r.body=lines(p,"body","想聊点什么？");r.idle=lines(p,"idle","我在这里陪你。");
    r.voice=text(p,"voice",64);
    if(r.voice.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=string::npos)r.voice.clear();
    auto u=api::field(p,"ui");
    r.accent=color(u,"accent",0xd0c2ff);r.background=color(u,"background",0x191831);r.panel=color(u,"panel",0x2b294b);
    r.horizon=color(u,"horizon",0xda8aa6);r.heart=color(u,"heart",0xff78ab);
    r.clock=!cJSON_IsFalse(api::field(u,"clock"));r.date=!cJSON_IsFalse(api::field(u,"date"));
    auto secs=api::field(u,"collapse_seconds");
    r.collapse=cJSON_IsNumber(secs)?clamp(secs->valueint,10,600):30;
    r.button=text(u,"stand_button",12,"桌宠");r.hold=text(u,"hold_button",27,"按住说话");
    out=move(r);return true;
}
inline bool directory(const string&s){
    struct stat st{};return !lstat(s.c_str(),&st)&&S_ISDIR(st.st_mode);
}
inline vector<string> candidates(const string&dir){
    vector<string> found;
    if(dir.rfind("/mnt/sdcard/GlassData/",0)||!directory(dir))return found;
    if(!access((dir+"/role.json").c_str(),R_OK))found.push_back(dir);
    DIR*d=opendir(dir.c_str());if(!d)return found;
    while(auto e=readdir(d)){
        if(e->d_name[0]=='.'||found.size()>=64)continue;
        string sub=dir+"/"+e->d_name;
        if(directory(sub)&&!access((sub+"/role.json").c_str(),R_OK))found.push_back(sub);
    }
    closedir(d);
    sort(found.begin(),found.end());return found;
}
}
