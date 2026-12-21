#pragma once
#include <alsa/asoundlib.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <unistd.h>

namespace sound {
using namespace std;
inline atomic<bool> cancel{false}, finish{false};
inline atomic<int> level{0},recordMs{0};
inline int64_t now(){return chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now().time_since_epoch()).count();}
struct Audio {
    snd_pcm_t* p=nullptr;
    ~Audio(){if(p){snd_pcm_drop(p);snd_pcm_close(p);}level=0;}
};
inline void check(){if(cancel.load())throw string("已取消");}
inline string record(){
    Audio a;
    if(snd_pcm_open(&a.p,"hw:0,0",SND_PCM_STREAM_CAPTURE,SND_PCM_NONBLOCK)<0)throw string("麦克风正被占用");
    auto p=a.p;
    snd_pcm_hw_params_t* params;snd_pcm_hw_params_alloca(&params);
    if(snd_pcm_hw_params_any(p,params)<0||
       snd_pcm_hw_params_set_access(p,params,SND_PCM_ACCESS_RW_INTERLEAVED)<0||
       snd_pcm_hw_params_set_format(p,params,SND_PCM_FORMAT_S32_LE)<0||
       snd_pcm_hw_params_set_channels(p,params,2)<0||
       snd_pcm_hw_params_set_rate(p,params,48000,0)<0||
       snd_pcm_hw_params_set_period_size(p,params,1024,0)<0||
       snd_pcm_hw_params_set_buffer_size(p,params,4096)<0||
       snd_pcm_hw_params(p,params)<0||snd_pcm_start(p)<0)throw string("无法启动录音");
    string wav(44,'\0');wav.reserve(641024);
    int skip=9600,phase=0,acc=0,peak=0;
    auto start=now(),last=start;
    while(!finish&&now()-start<20000){
        check();
        int32_t buf[1920];int n=snd_pcm_readi(p,buf,960);
        if(now()-last>1500)throw string("录音超时");
        if(n<=0){
            if(n<0&&n!=-EAGAIN&&snd_pcm_recover(p,n,1)<0)throw string("录音中断");
            usleep(6000);continue;
        }
        last=now();int hi=0;
        for(int k=0;k<n;++k){
            if(skip){--skip;continue;}
            acc+=buf[2*k]>>16;
            if(++phase==3){
                int16_t v=acc/3;acc=phase=0;
                hi=max(hi,abs(int(v)));wav.append((const char*)&v,2);
            }
        }
        level=hi;peak=max(peak,hi);recordMs=(wav.size()-44)/32;
    }
    check();
    if(!finish)throw string("录音超过 20 秒，未发送");
    if(recordMs<260)throw string("按住说话，松开发送");
    if(peak<24)throw string("未听清，请靠近麦克风");
    uint32_t size=wav.size()-44;
    uint32_t hdr[]={0x46464952,36+size,0x45564157,0x20746d66,16,0x10001,16000,32000,0x100002,0x61746164,size};
    memcpy(wav.data(),hdr,44);
    return wav;
}
struct Pcm {
    const char* data=nullptr;
    unsigned rate=24000,channels=1,frames=0;
};
inline Pcm parse(const string& in,bool raw){
    Pcm a;
    auto b=in.data();size_t n=in.size();
    auto rd=[&](size_t at,int k){uint32_t v=0;memcpy(&v,b+at,k);return v;};
    if(n>=12&&!memcmp(b,"RIFF",4)&&!memcmp(b+8,"WAVE",4)){
        bool fmt=false;
        for(size_t i=12;i+8<=n;){
            auto len=rd(i+4,4);auto tag=b+i;i+=8;
            if(!memcmp(tag,"data",4)&&fmt){
                a.data=b+i;a.frames=min<size_t>(len,n-i)/(2*a.channels);break;
            }
            if(len>n-i)break;
            if(!memcmp(tag,"fmt ",4)&&len>=16){
                a.channels=rd(i+2,2);a.rate=rd(i+4,4);
                fmt=rd(i,2)==1&&rd(i+14,2)==16&&a.channels>=1&&a.channels<=2&&a.rate>=8000&&a.rate<=48000;
            }
            i+=len+(len&1);
        }
    }else if(raw&&n%2==0){a.data=b;a.frames=n/2;}
    if(!a.data||!a.frames||a.frames>a.rate*90)throw string("需要 16 位 WAV 或 24k PCM");
    return a;
}
inline void play(const string& in,bool raw=false){
    check();auto s=parse(in,raw);
    Audio a;
    if(snd_pcm_open(&a.p,"default",SND_PCM_STREAM_PLAYBACK,SND_PCM_NONBLOCK)<0||
        snd_pcm_set_params(a.p,SND_PCM_FORMAT_S16_LE,SND_PCM_ACCESS_RW_INTERLEAVED,2,48000,1,64000)<0)
        throw string("扬声器忙，请先暂停其他播放");
    auto sample=[&](unsigned idx,int ch){
        int16_t v;
        memcpy(&v,s.data+2*(idx*s.channels+min<unsigned>(ch,s.channels-1)),2);return int(v);
    };
    uint64_t phase=0;int64_t last=now();
    while(phase/48000<s.frames){
        check();
        int16_t buf[960];int frames=0;long long sq=0;
        while(frames<480&&phase/48000<s.frames){
            unsigned pos=phase/48000;int fraction=phase%48000;
            for(int c=0;c<2;c++){
                int v=(sample(pos,c)*(48000-fraction)+sample(min(s.frames-1,pos+1),c)*fraction)/48000;
                buf[frames*2+c]=v;
                if(!c)sq+=v*v;
            }
            phase+=s.rate;frames++;
        }
        level=int(sqrt(double(sq)/frames));
        for(int done=0;done<frames;){
            check();int n=snd_pcm_writei(a.p,buf+done*2,frames-done);
            if(n>0){last=now();done+=n;continue;}
            if((n<0&&n!=-EAGAIN&&snd_pcm_recover(a.p,n,1)<0)||now()-last>1500)throw string("播放中断");
            usleep(4000);
        }
    }
    while(!cancel&&now()-last<500&&snd_pcm_drain(a.p)==-EAGAIN)usleep(6000);
}
}
