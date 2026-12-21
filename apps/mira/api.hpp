#pragma once
#include "sound.hpp"
#include "cJSON.h"
#include <curl/curl.h>
#include <memory>
#include <fcntl.h>
#include <sys/stat.h>
#include <vector>
#include <array>
namespace api {
using namespace std;
using Json=unique_ptr<cJSON,decltype(&cJSON_Delete)>;
inline Json obj(cJSON *p=cJSON_CreateObject()){return Json(p,cJSON_Delete);}
inline cJSON *field(cJSON *p,const char*k){return cJSON_GetObjectItemCaseSensitive(p,k);}
inline string value(cJSON*p,const char*k,string fallback=""){
    auto v=field(p,k);return cJSON_IsString(v)?v->valuestring:fallback;
}
inline string dump(cJSON*p){
    unique_ptr<char,decltype(&cJSON_free)> v(cJSON_PrintUnformatted(p),cJSON_free);
    if(!v)throw string("内存不足");
    return v.get();
}
struct Service {string url,model,key;};
struct Config {
    array<Service,3> svc{{
        {"https://api.openai.com/v1/audio/transcriptions","whisper-1",""},
        {"https://api.openai.com/v1/chat/completions","gpt-4o-mini",""},
        {"https://api.openai.com/v1/audio/speech","tts-1",""}
    }};
    string voice="alloy";
    bool spoken=true,pcm=false;
};
constexpr const char *names[]={"asr","chat","tts"};
inline bool nativeVoice(const Service&s){
    return s.url=="https://api.deepseek.com/v1/tools/asr"||s.url=="https://api.deepseek.com/v1/tools/tts";
}
inline bool valid(const string&s){
    if(s.empty()||s.size()>1024)return false;
    for(unsigned char c:s)if(c<=32||c==127)return false;
    return true;
}
inline bool urlOK(const string&s){
    if(!valid(s)||s.find_first_of("@#\\")!=string::npos)return false;
#ifdef MIRA_LOOPBACK_TEST
    if(s.rfind("http://127.0.0.1:",0)==0)return true;
#endif
    return s.rfind("https://",0)==0&&s.find('/',8)>8&&s.find('/',8)!=string::npos;
}
inline Config load(const string&path){
    Config cfg;
    int fd=open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return cfg;
    char buf[16385];auto n=read(fd,buf,sizeof(buf)-1);close(fd);
    if(n<=0)return cfg;
    buf[n]=0;
    auto j=obj(cJSON_Parse(buf));
    for(int i=0;i<3;i++){
        auto node=field(j.get(),names[i]);auto&s=cfg.svc[i];
        s.url=value(node,"url",s.url);s.model=value(node,"model",s.model);
        s.key=value(node,"key");
    }
    cfg.voice=value(j.get(),"voice","alloy");
    cfg.pcm=value(j.get(),"format")=="pcm";
    cfg.spoken=!cJSON_IsFalse(field(j.get(),"spoken"));
    return cfg;
}
inline void save(const Config&cfg,const string&path){
    auto j=obj();
    for(int i=0;i<3;i++){
        auto s=cJSON_AddObjectToObject(j.get(),names[i]);auto&v=cfg.svc[i];
        cJSON_AddStringToObject(s,"url",v.url.c_str());cJSON_AddStringToObject(s,"model",v.model.c_str());
        cJSON_AddStringToObject(s,"key",v.key.c_str());
    }
    cJSON_AddStringToObject(j.get(),"voice",cfg.voice.c_str());
    cJSON_AddStringToObject(j.get(),"format",cfg.pcm?"pcm":"wav");
    cJSON_AddBoolToObject(j.get(),"spoken",cfg.spoken);
    string text=dump(j.get()),tmp=path+".new";
    int fd=open(tmp.c_str(),O_CREAT|O_TRUNC|O_NOFOLLOW|O_WRONLY|O_CLOEXEC,0600);
    if(fd<0)throw string("账号目录不可用");
    bool ok=fchmod(fd,0600)==0&&write(fd,text.data(),text.size())==ssize_t(text.size())&&fsync(fd)==0;
    close(fd);
    if(!ok||rename(tmp.c_str(),path.c_str())){unlink(tmp.c_str());throw string("保存失败");}
}
struct Response{
    string bytes;
    size_t limit;
    static size_t receive(char*p,size_t a,size_t b,void*ctx){
        auto&r=*(Response*)ctx;
        if(sound::cancel||a*b>r.limit-r.bytes.size())return 0;
        try{r.bytes.append(p,a*b);}catch(...){return 0;}
        return a*b;
    }
};
inline int progress(void*,curl_off_t,curl_off_t,curl_off_t,curl_off_t){return sound::cancel?1:0;}
struct Request {
    CURL *c=curl_easy_init();
    curl_slist *headers=nullptr;
    curl_mime *mime=nullptr;
    ~Request(){curl_slist_free_all(headers);curl_mime_free(mime);if(c)curl_easy_cleanup(c);}
    void add(string h){
        auto head=curl_slist_append(headers,h.c_str());if(!head)throw string("内存不足");headers=head;
    }
};
inline string post(const Service&s,int type,const string&body){
    sound::check();
    if(!valid(s.key)||!urlOK(s.url)||(!nativeVoice(s)&&!valid(s.model)))throw string("请检查接口地址、模型和密钥");
    Request req;auto c=req.c;if(!c)throw string("网络初始化失败");
    Response res{{},type==2?6u*1024*1024:128u*1024};
    req.add("Authorization: Bearer "+s.key);req.add("Expect:");
    curl_easy_setopt(c,CURLOPT_URL,s.url.c_str());
    curl_easy_setopt(c,CURLOPT_CAINFO,"/usr/share/glass/web-ca.pem");
    curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);
    curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
    curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);
    curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,10L);
    curl_easy_setopt(c,CURLOPT_TIMEOUT,45L);
    curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,Response::receive);
    curl_easy_setopt(c,CURLOPT_WRITEDATA,&res);
    curl_easy_setopt(c,CURLOPT_NOPROGRESS,0L);
    curl_easy_setopt(c,CURLOPT_XFERINFOFUNCTION,progress);
    if(type==0){
        req.mime=curl_mime_init(c);
        if(!nativeVoice(s)){
            auto model=curl_mime_addpart(req.mime);
            if(!model||curl_mime_name(model,"model")||curl_mime_data(model,s.model.c_str(),CURL_ZERO_TERMINATED))
                throw string("模型参数错误");
        }
        auto audio=curl_mime_addpart(req.mime);
        if(!audio||
           curl_mime_name(audio,"file")||curl_mime_filename(audio,"speech.wav")||curl_mime_type(audio,"audio/wav")||
           curl_mime_data(audio,body.data(),body.size()))throw string("录音封装失败");
        curl_easy_setopt(c,CURLOPT_MIMEPOST,req.mime);
    }else{
        req.add("Content-Type: application/json");
        curl_easy_setopt(c,CURLOPT_POSTFIELDS,body.c_str());
        curl_easy_setopt(c,CURLOPT_POSTFIELDSIZE,long(body.size()));
    }
    curl_easy_setopt(c,CURLOPT_HTTPHEADER,req.headers);
    auto err=curl_easy_perform(c);
    sound::check();
    if(err==CURLE_OPERATION_TIMEDOUT)throw string("连接超时");
    if(err==CURLE_WRITE_ERROR)throw string("回复文件过大");
    if(err!=CURLE_OK)throw string("网络或证书错误 ")+to_string(err);
    long code=0;curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&code);
    if(code<200||code>=300)throw string("接口返回 ")+to_string(code);
    if(type==2){
        char*ct=nullptr;curl_easy_getinfo(c,CURLINFO_CONTENT_TYPE,&ct);
        string mime=ct?ct:"";
        if(res.bytes.compare(0,4,"RIFF")&&mime.rfind("audio/pcm",0)&&mime.rfind("application/octet-stream",0)&&mime.rfind("audio/raw",0))
            throw string("请检查合成音频格式");
    }
    return move(res.bytes);
}
inline string checked(string v){
    if(v.find_first_not_of(" \r\n\t")==string::npos)throw string("接口没有返回文字");
    if(v.size()>4096)throw string("回复太长，请缩短问题");
    return v;
}
inline string transcribe(const Config&cfg,const string&wav){
    auto j=obj(cJSON_Parse(post(cfg.svc[0],0,wav).c_str()));
    return checked(value(j.get(),"text"));
}
using Turns=vector<pair<string,string>>;
inline string chat(const Config&cfg,const Turns&history,const string&prompt,const string&persona=""){
    auto j=obj();auto&s=cfg.svc[1];
    cJSON_AddStringToObject(j.get(),"model",s.model.c_str());
    if(s.url.rfind("https://api.deepseek.com/",0)==0){
        cJSON_AddStringToObject(cJSON_AddObjectToObject(j.get(),"thinking"),"type","disabled");
        cJSON_AddNumberToObject(j.get(),"max_tokens",320);
    }
    auto a=cJSON_AddArrayToObject(j.get(),"messages");
    auto add=[&](const char*role,const string&text){
        auto m=cJSON_CreateObject();cJSON_AddItemToArray(a,m);
        cJSON_AddStringToObject(m,"role",role);cJSON_AddStringToObject(m,"content",text.c_str());
    };
    add("system",persona+"\n默认用中文口语简短回答，通常两三句，尽量在100字内。不要用 Markdown、舞台指示或动作旁白。");
    for(auto&turn:history){add("user",turn.first);add("assistant",turn.second);}
    add("user",prompt);
    auto r=obj(cJSON_Parse(post(s,1,dump(j.get())).c_str()));
    return checked(value(field(cJSON_GetArrayItem(field(r.get(),"choices"),0),"message"),"content"));
}
inline string speech(const Config&cfg,const string&text){
    auto j=obj();auto&s=cfg.svc[2];
    if(nativeVoice(s)){
        cJSON_AddStringToObject(j.get(),"text",text.c_str());
        cJSON_AddStringToObject(j.get(),"voice_id",cfg.voice.c_str());
        cJSON_AddStringToObject(j.get(),"format",cfg.pcm?"pcm":"wav");
        return post(s,2,dump(j.get()));
    }
    cJSON_AddStringToObject(j.get(),"model",s.model.c_str());
    cJSON_AddStringToObject(j.get(),"voice",cfg.voice.c_str());
    cJSON_AddStringToObject(j.get(),"input",text.c_str());
    cJSON_AddStringToObject(j.get(),"response_format",cfg.pcm?"pcm":"wav");
    return post(s,2,dump(j.get()));
}
}
