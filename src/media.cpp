#include "common.hpp"
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <dirent.h>
#include <alsa/asoundlib.h>
#include <turbojpeg.h>
#include <png.h>
#include <curl/curl.h>
#include <condition_variable>
extern "C" {
#include "sonic.h"
}
#include <im2d.h>
extern "C" {
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}
vector<Entry> files;
static void walk(string dir,int depth,int&limit){
    if(depth>8||limit<=0)return;
    DIR*d=opendir(dir.c_str());if(!d)return;
    while(limit>0){
        auto*p=readdir(d);if(!p)break;
        if(p->d_name[0]=='.')continue;
        string name=p->d_name,full=dir+"/"+name;
        if(name=="System Volume Information"||name=="LOST.DIR"||name=="GlassApps"||name=="$RECYCLE.BIN"||
           (dir==TF&&(!strcasecmp(name.c_str(),"GlassCache")||!strcasecmp(name.c_str(),"GlassData"))))continue;
        struct stat st{};
        if(lstat(full.c_str(),&st))continue;
        if(S_ISDIR(st.st_mode)){walk(full,depth+1,limit);continue;}
        if(!S_ISREG(st.st_mode)||!st.st_size)continue;
        auto at=name.rfind('.');if(at==string::npos)continue;
        auto ext=name.substr(at);for(char&c:ext)c=tolower((unsigned char)c);
        int kind=-1;
        if(ext==".gapp"&&dir=="/mnt/sdcard/Apps")kind=FILES;
        if(ext==".jpg"||ext==".jpeg"||ext==".png")kind=PHOTO;
        if(ext==".mp4"||ext==".m4v"||ext==".h264"||ext==".avi"||ext==".mov"||ext==".mkv")kind=VIDEO;
        if(ext==".wav"||ext==".flac"||ext==".mp3"||ext==".aac"||ext==".m4a"||ext==".ogg")kind=full.find("/Recordings/")!=string::npos?RECORD:MUSIC;
        if(kind>=0){files.push_back({full,kind,long((st.st_size+1023)/1024)});limit--;}
    }
    closedir(d);
}
void scan(){
    files.clear();int n=512;if(mounted())walk(TF,0,n);
    
    stable_sort(files.begin(),files.end(),[](const Entry&a,const Entry&b){
        if(a.kind==RECORD&&b.kind==RECORD)return a.path>b.path;
        if(a.kind==RECORD||b.kind==RECORD)return a.kind==RECORD;
        return a.path<b.path;
    });
}
static pair<int,int> fit(int w,int h,int mw,int mh){
    double f=min(double(mw)/w,double(mh)/h);
    return {max(2,int(f*w)&~1),max(2,int(f*h)&~1)};
}
bool picture(const string&name,Bitmap&out,int mw,int mh){
    FILE*f=fopen(name.c_str(),"rb");if(!f)return false;
    auto closer=[](FILE*p){fclose(p);};unique_ptr<FILE,decltype(closer)> file(f,closer);
    uint8_t head[8]={};if(fread(head,1,8,f)!=8)return false;rewind(f);
    vector<uint32_t> rgb;
    int w=0,h=0;
    if(!png_sig_cmp(head,0,8)){
        png_image im{};im.version=PNG_IMAGE_VERSION;
        if(!png_image_begin_read_from_stdio(&im,f))return false;
        if(!im.width||!im.height||im.width>8192||im.height>8192||(uint64_t)im.width*im.height>4000000){png_image_free(&im);return false;}
        im.format=PNG_FORMAT_BGRA;w=im.width;h=im.height;rgb.resize(w*h);
        if(!png_image_finish_read(&im,nullptr,rgb.data(),0,nullptr)){png_image_free(&im);return false;}
        png_image_free(&im);
    }else{
        fseek(f,0,SEEK_END);long bytes=ftell(f);rewind(f);if(bytes<=0||bytes>12000000)return false;
        vector<uint8_t> buf(bytes);if(fread(buf.data(),1,bytes,f)!=(size_t)bytes)return false;
        tjhandle tj=tjInitDecompress();if(!tj)return false;
        int sub,cs,count=0;
        if(tjDecompressHeader3(tj,buf.data(),bytes,&w,&h,&sub,&cs)||w<=0||h<=0||w>16000||h>16000){tjDestroy(tj);return false;}
        auto target=fit(w,h,mw,mh);auto factors=tjGetScalingFactors(&count);
        int dw=w,dh=h;
        for(int i=0;i<count;i++){
            int tw=TJSCALED(w,factors[i]),th=TJSCALED(h,factors[i]);
            if(tw<=dw&&tw>=target.first&&th>=target.second){dw=tw;dh=th;}
        }
        if(dw*dh>4000000){tjDestroy(tj);return false;}
        w=dw;h=dh;rgb.resize(w*h);
        int ret=tjDecompress2(tj,buf.data(),bytes,(unsigned char*)rgb.data(),w,0,h,TJPF_BGRA,TJFLAG_FASTDCT);
        tjDestroy(tj);if(ret<0)return false;
    }
    auto [dw,dh]=fit(w,h,mw,mh);out.resize(dw,dh);
    auto*s=sws_getContext(w,h,AV_PIX_FMT_BGRA,dw,dh,AV_PIX_FMT_BGRA,SWS_BILINEAR,nullptr,nullptr,nullptr);
    if(!s)return false;
    uint8_t *src[4]={(uint8_t*)rgb.data()},*dst[4]={(uint8_t*)out.pix.data()};
    int in[4]={w*4},stride[4]={dw*4};
    sws_scale(s,src,in,0,h,dst,stride);sws_freeContext(s);return true;
}
struct Dma{
    int fd=-1;uint8_t* ptr=nullptr;size_t len=0;
    ~Dma(){reset();}
    void reset(){if(ptr)munmap(ptr,len);if(fd>=0)close(fd);fd=-1;ptr=nullptr;}
    bool alloc(size_t n){
        if(ptr&&len>=n)return true;
        reset();int heap=open("/dev/dma_heap/linux,cma",O_RDWR|O_CLOEXEC);if(heap<0)return false;
        dma_heap_allocation_data d{};d.len=(n+4095)&~4095;d.fd_flags=O_RDWR|O_CLOEXEC;
        int r=ioctl(heap,DMA_HEAP_IOCTL_ALLOC,&d);close(heap);if(r)return false;
        fd=d.fd;len=d.len;auto a=mmap(nullptr,len,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
        if(a==MAP_FAILED){reset();return false;}ptr=(uint8_t*)a;return true;
    }
    void sync(int mode){dma_buf_sync op{};op.flags=mode;ioctl(fd,DMA_BUF_IOCTL_SYNC,&op);}
};
namespace av{atomic<int> orientation{};int frameAngle=0;}
struct Convert{
    int angle=0;vector<uint32_t> tmp;
    Dma src,dst;SwsContext*sw=nullptr;bool hw=true,logged=false;
    ~Convert(){sws_freeContext(sw);}
    bool rgb(AVFrame*f,Bitmap&b){
        int w=f->width,h=f->height;if(w<2||h<2)return false;
        int mode=av::orientation;
        angle=(mode==2||(mode==0&&w>h))?90:mode==3?270:0;
        auto [dw,dh]=angle?fit(w,h,854,480):fit(w,h,456,372);dw=max(4,dw&~3);dh=max(4,dh&~3);
        int bw=angle?dh:dw,bh=angle?dw:dh;
        b.resize(bw,bh);
        if(hw&&f->format==AV_PIX_FMT_YUV420P&&w%4==0&&!(h&1)&&w<=1280&&h<=1280&&src.alloc(w*h*3/2)&&dst.alloc(dw*dh*4)){
            src.sync(DMA_BUF_SYNC_START|DMA_BUF_SYNC_WRITE);
            uint8_t*p=src.ptr;
            for(int k=0;k<3;k++)for(int y=0;y<(k?h/2:h);y++){
                int n=k?w/2:w;memcpy(p,f->data[k]+f->linesize[k]*y,n);p+=n;
            }
            src.sync(DMA_BUF_SYNC_END|DMA_BUF_SYNC_WRITE);
            auto a=wrapbuffer_fd(src.fd,w,h,RK_FORMAT_YCbCr_420_P);
            auto z=wrapbuffer_fd(dst.fd,bw,bh,RK_FORMAT_BGRA_8888);
            IM_STATUS r=improcess(a,z,{}, {},{}, {},IM_SYNC|(angle==90?IM_HAL_TRANSFORM_ROT_90:angle==270?IM_HAL_TRANSFORM_ROT_270:0));
            if(r==IM_STATUS_SUCCESS){
                dst.sync(DMA_BUF_SYNC_START|DMA_BUF_SYNC_READ);
                memcpy(b.pix.data(),dst.ptr,dw*dh*4);
                dst.sync(DMA_BUF_SYNC_END|DMA_BUF_SYNC_READ);
                if(!logged)fprintf(stderr,"RGA2 YUV420P %dx%d -> BGRA %dx%d rot=%d OK\n",w,h,bw,bh,angle);
                logged=true;return true;
            }
            fprintf(stderr,"RGA2 fallback %d\n",(int)r);hw=false;
        }
        sw=sws_getCachedContext(sw,w,h,(AVPixelFormat)f->format,dw,dh,AV_PIX_FMT_BGRA,SWS_FAST_BILINEAR,nullptr,nullptr,nullptr);
        if(!sw)return false;
        if(angle)tmp.resize(dw*dh);
        uint8_t *out[4]={(uint8_t*)(angle?tmp.data():b.pix.data())};int stride[4]={dw*4};
        if(sws_scale(sw,f->data,f->linesize,0,h,out,stride)<=0)return false;
        if(angle)for(int j=0;j<dh;j+=16)for(int i=0;i<dw;i++)for(int y=j;y<min(dh,j+16);y++)
            b.pix[angle==90?(i*dh+dh-1-y):((dw-1-i)*dh+y)]=tmp[y*dw+i];
        return true;
    }
};
namespace av{
atomic<bool> active{},paused{},recording{},busy{},endedAudio{};
atomic<int> elapsed{},duration{},level{},frames{};
static atomic<bool> finish{};
static atomic<int> target{-1};
static mutex mx;
static thread worker;
atomic<int> speed{100};atomic<bool> audioOnly{false};int frameMs=0;static bool fresh;static int lastAngle,lastMs;
static Bitmap last;
string path;
static string msg,detail;
static void say(const string&s){lock_guard<mutex> l(mx);msg=s;if(!s.empty())fprintf(stderr,"%s\n",s.c_str());}
string message(){lock_guard<mutex> l(mx);return msg;}
string quality(){lock_guard<mutex> l(mx);return detail;}
bool frame(Bitmap&o){
    lock_guard<mutex> l(mx);if(!fresh)return false;frameAngle=lastAngle;frameMs=lastMs;
    o.resize(last.d.header.w,last.d.header.h);o.pix.swap(last.pix);
    o.d.data=(const uint8_t*)o.pix.data();last.d.data=(const uint8_t*)last.pix.data();fresh=false;return true;
}
static int volumeIO(int v){
    snd_ctl_t*ctl=nullptr;
    if(snd_ctl_open(&ctl,"hw:0",0)<0)return -1;
    snd_ctl_elem_value_t *e;snd_ctl_elem_value_alloca(&e);
    snd_ctl_elem_value_set_interface(e,SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_value_set_name(e,"Master Playback Volume");
    int res=-1;
    if(snd_ctl_elem_read(ctl,e)>=0){
        res=snd_ctl_elem_value_get_integer(e,0);
        if(v>=0){for(int i=0;i<2;i++)snd_ctl_elem_value_set_integer(e,i,v);if(snd_ctl_elem_write(ctl,e)>=0)res=v;}
    }
    snd_ctl_close(ctl);return res;
}
int master(){return volumeIO(-1);}
void master(int v){volumeIO(clamp(v,0,100));}
void stop(){
    audioOnly=false;finish=true;if(worker.joinable())worker.join();active=false;paused=false;busy=false;recording=false;
    endedAudio=false;
    lock_guard<mutex> l(mx);fresh=false;last=Bitmap{};target=-1;level=0;
}
void seek(int sec){if(active&&!recording&&duration>0)target=max(0,min(sec,duration.load()-1));}
#include "stream.inc"
struct Player {
    bool eof=false;
    int64_t decodedSamples=0;
    Stream stream,sound;
    AVFormatContext *music=nullptr;
    int64_t audioPos=-1;
    bool audioEnd=false;
    AVPacket *ap=av_packet_alloc();
    AVFormatContext *ic=nullptr;
    AVCodecContext *vc=nullptr,*ac=nullptr;
    AVFrame *fr=av_frame_alloc();AVPacket *pk=av_packet_alloc();
    SwrContext *swr=nullptr;snd_pcm_t*pcm=nullptr;
    int vi=-1,ai=-1,displayed=0;int64_t startms=0,basepts=0,guess=0,dropTo=-1;bool seeking=false;double fps=25;
    Convert convert;Bitmap next;vector<int16_t> samples;
    sonicStream tempo=nullptr;
    int rate=100;
    int64_t wall(int64_t pts)const{return pts*100/rate;}
    int64_t mediaTime()const{return (nowms()-startms)*rate/100;}
    void output(int16_t*buf,int n){
        for(int ofs=0;ofs<n&&!finish&&target<0;){
            int r=snd_pcm_writei(pcm,buf+ofs*2,n-ofs);
            if(r<0){if(snd_pcm_recover(pcm,r,1)<0){say("音频输出中断");finish=true;break;}}
            else ofs+=r;
        }
    }
    void drainTempo(){
        if(!tempo)return;
        int16_t buf[4096];int n;
        while(!finish&&(n=sonicReadShortFromStream(tempo,buf,2048))>0)output(buf,n);
    }
    void setTempo(int percent){
        if(tempo){sonicFlushStream(tempo);drainTempo();sonicDestroyStream(tempo);tempo=nullptr;}
        if(percent!=100&&pcm){
            tempo=sonicCreateStream(48000,2);
            if(!tempo){percent=100;speed=100;say("倍速初始化失败");}
            else sonicSetSpeed(tempo,float(percent)*.01f);
        }
        auto t=mediaTime();rate=percent;startms=nowms()-wall(t);
        if(qa)fprintf(stderr,"tempo %d media_ms=%lld wall_ms=%lld\n",rate,(long long)t,(long long)nowms());
    }
    ~Player(){
        if(tempo)sonicDestroyStream(tempo);
        if(pcm){snd_pcm_drop(pcm);snd_pcm_close(pcm);}
        av_packet_free(&ap);avformat_close_input(&music);av_packet_free(&pk);av_frame_free(&fr);swr_free(&swr);
        avcodec_free_context(&ac);avcodec_free_context(&vc);avformat_close_input(&ic);
    }
    static int available(){
        FILE*f=fopen("/proc/meminfo","r");int kb=0;char line[160];
        if(f){while(fgets(line,sizeof line,f))if(sscanf(line,"MemAvailable: %d",&kb)==1)break;fclose(f);}
        return kb;
    }
    bool codec(int id,AVCodecContext**cc){
        if(id<0)return false;
        auto par=(cc==&ac&&music?music:ic)->streams[id]->codecpar;
        auto dec=avcodec_find_decoder(par->codec_id);if(!dec)return false;
        *cc=avcodec_alloc_context3(dec);if(!*cc)return false;
        if(avcodec_parameters_to_context(*cc,par)<0)return false;
        (*cc)->thread_count=par->codec_type==AVMEDIA_TYPE_VIDEO?3:1;
        if(stream.io&&par->codec_id==AV_CODEC_ID_H264&&int64_t(par->width)*par->height>1280*720)(*cc)->thread_count=1;
        if(par->codec_id==AV_CODEC_ID_AV1)(*cc)->flags|=AV_CODEC_FLAG_LOW_DELAY;(*cc)->max_pixels=1920*1088;
        return avcodec_open2(*cc,dec,nullptr)>=0;
    }
    bool openfile(bool video,const string&path){
        ic=avformat_alloc_context();if(!ic)return false;
        ic->interrupt_callback.callback=[](void*)->int{return finish?1:0;};
        ic->probesize=1024*512;ic->max_analyze_duration=1500000;
        AVDictionary* opt=nullptr;
        av_dict_set(&opt,"protocol_whitelist","file",0);
        bool online=path.rfind("https://",0)==0;
        auto split=path.find("\n\n");
        if(online&&!stream.attach(ic,path.substr(0,split))){av_dict_free(&opt);return false;}
        int opened=avformat_open_input(&ic,online?"stream.mp4":path.c_str(),nullptr,&opt);av_dict_free(&opt);
        if(opened<0||avformat_find_stream_info(ic,nullptr)<0){if(online)say("视频预读失败，请重试");return false;}
        if(online&&split!=string::npos){
            music=avformat_alloc_context();if(!music)return false;
            music->interrupt_callback=ic->interrupt_callback;
            music->probesize=131072;music->max_analyze_duration=300000;
            if(!sound.attach(music,path.substr(split+2)))return false;
            av_dict_set(&opt,"protocol_whitelist","file",0);
            int rc=avformat_open_input(&music,"sound.mp4",nullptr,&opt);av_dict_free(&opt);
            if(rc<0||avformat_find_stream_info(music,nullptr)<0){say("音频预读失败，请重试");return false;}
        }
        ai=av_find_best_stream(music?music:ic,AVMEDIA_TYPE_AUDIO,-1,-1,nullptr,0);
        vi=video?av_find_best_stream(ic,AVMEDIA_TYPE_VIDEO,-1,-1,nullptr,0):-1;
        if(video){
            if(!codec(vi,&vc)){say("没有可解码的视频轨道");return false;}
            if(vc->width*int64_t(vc->height)>1280*720){
                int kb=available();
                if(kb&&kb<46080){say("内存不足，请选择 480p");return false;}
            }
            if(vc->width>1920||vc->height>1920||(int64_t)vc->width*vc->height>1920*1080){
                say("视频分辨率超过 1080p");return false;
            }
            auto rate=av_guess_frame_rate(ic,ic->streams[vi],nullptr);
            if(rate.num&&rate.den)fps=av_q2d(rate);
        }
        if(codec(ai,&ac)){
            int64_t layout=ac->channel_layout?ac->channel_layout:av_get_default_channel_layout(ac->channels);
            swr=swr_alloc_set_opts(nullptr,AV_CH_LAYOUT_STEREO,AV_SAMPLE_FMT_S16,48000,layout,ac->sample_fmt,ac->sample_rate,0,nullptr);
            if(!swr||swr_init(swr)<0||snd_pcm_open(&pcm,"default",SND_PCM_STREAM_PLAYBACK,0)<0||
              snd_pcm_set_params(pcm,SND_PCM_FORMAT_S16_LE,SND_PCM_ACCESS_RW_INTERLEAVED,2,48000,1,85000)<0){
                if(pcm)snd_pcm_close(pcm);pcm=nullptr;ai=-1;say("音频输出不可用");
            }
        }else ai=-1;
        if(!vc&&!pcm)return false;
        if(music&&!pcm){say("在线音轨不可用");return false;}
        if(online&&vc){
            lock_guard<mutex> l(mx);detail=to_string(min(vc->width,vc->height))+"p";
            fprintf(stderr,"network: %dx%d dash=%d fps=%.2f\n",vc->width,vc->height,music?1:0,fps);
        }
        duration=ic->duration>0?int((ic->duration+AV_TIME_BASE/2)/AV_TIME_BASE):0;
        basepts=ic->start_time==AV_NOPTS_VALUE?0:ic->start_time/1000;
        fprintf(stderr,"media v=%s a=%s duration=%d\n",vc?avcodec_get_name(vc->codec_id):"-",ac?avcodec_get_name(ac->codec_id):"-",duration.load());
        return true;
    }
    void process(AVCodecContext*cc,AVPacket*p,bool video){
        if(!cc||avcodec_send_packet(cc,p)<0)return;
        while(!finish&&target<0&&avcodec_receive_frame(cc,fr)>=0){
            if(video){
                if((displayed&3)==0&&int64_t(fr->width)*fr->height>1280*720){
                    int freeKB=available();
                    if(freeKB>0&&freeKB<11000){
                        say("内存不足，已停止高分辨率播放");
                        fprintf(stderr,"video memory stop available=%d KiB\n",freeKB);finish=true;av_frame_unref(fr);return;
                    }
                }
                int64_t pts=fr->best_effort_timestamp==AV_NOPTS_VALUE?guess:
                    av_rescale_q(fr->best_effort_timestamp,ic->streams[vi]->time_base,{1,1000})-basepts;
                guess=pts+(int64_t)(1000/max(1.,fps));
                if(qa&&displayed%120==0&&music&&pcm){
                    snd_pcm_sframes_t delay=0;snd_pcm_delay(pcm,&delay);
                    fprintf(stderr,"timing speed=%d pts=%lld audio_head_est=%lld wall=%lld\n",rate,(long long)pts,(long long)(audioPos-delay*rate/4800),(long long)nowms());
                }
                if(pts<dropTo){av_frame_unref(fr);continue;}
                if(seeking){startms=nowms()-wall(pts);seeking=false;}
                int64_t delay=startms+wall(pts)-nowms();
                if(delay>1200){startms=nowms()-wall(pts);delay=0;}
                if(delay< -115){startms=nowms()-wall(pts);delay=0;if(!music&&fr->width*fr->height>1280*720&&message().empty())say("解码速度不足，建议使用 360p / 480p AVC");}
                if(delay>=-115||!displayed){
                    if(audioOnly){
                        while(!finish&&target<0&&!paused&&nowms()<startms+wall(pts))usleep(4000);
                    }else if(convert.rgb(fr,next)){
                        while(!finish&&target<0&&!paused&&nowms()<startms+wall(pts))usleep(3000);
                        lock_guard<mutex> l(mx);swap(last,next);lastAngle=convert.angle;lastMs=int(pts);fresh=true;frames++;displayed++;
                    }
                }
            }else if(pcm){
                if(dropTo>=0&&fr->best_effort_timestamp!=AV_NOPTS_VALUE){
                    int64_t pts=av_rescale_q(fr->best_effort_timestamp,(music?music:ic)->streams[ai]->time_base,{1,1000})-basepts;
                    if(pts+1000LL*fr->nb_samples/ac->sample_rate<=dropTo){av_frame_unref(fr);continue;}
                    if(seeking){startms=nowms()-wall(pts);seeking=false;}
                }
                int count=swr_get_out_samples(swr,fr->nb_samples);
                if(count<=0||count>196608)continue;
                samples.resize(count*2);
                uint8_t*o=(uint8_t*)samples.data();
                int n=swr_convert(swr,&o,count,(const uint8_t**)fr->extended_data,fr->nb_samples);
                if(n>0)decodedSamples+=n;
                int peak=0;for(int j=0;j<n*2;j+=32)peak=max(peak,abs((int)samples[j]));level=peak;
                if(tempo&&n>0){
                    if(!sonicWriteShortToStream(tempo,samples.data(),n)){say("音频处理失败");finish=true;}
                    drainTempo();
                }else if(n>0)output(samples.data(),n);
            }
            elapsed=max(0,int(mediaTime()/1000));av_frame_unref(fr);
        }
    }
    void pump(int64_t to){
        while(music&&pcm&&!audioEnd&&!finish&&target<0&&audioPos<to){
            if(av_read_frame(music,ap)<0){
                audioEnd=true;
                if(music->pb->error<0&&music->pb->error!=AVERROR_EOF&&!finish)say("音频预读中断");
                break;
            }
            if(ap->stream_index==ai){
                int64_t pts=ap->pts==AV_NOPTS_VALUE?audioPos+20:av_rescale_q(ap->pts,music->streams[ai]->time_base,{1,1000})-basepts;
                audioPos=pts;process(ac,ap,false);
            }
            av_packet_unref(ap);
        }
    }
    void run(){
        startms=nowms();busy=false;
        bool listening=false;int report=-1;
        while(!finish){
            if(vc&&speed!=rate)setTempo(speed.load());
            int s=target.exchange(-1);
            if(s>=0&&av_seek_frame(ic,-1,(s*1000LL+basepts)*1000,AVSEEK_FLAG_BACKWARD)>=0){
                if(music){av_seek_frame(music,-1,(s*1000LL+basepts)*1000,AVSEEK_FLAG_BACKWARD);audioEnd=false;audioPos=-1;}
                if(vc)avcodec_flush_buffers(vc);if(ac)avcodec_flush_buffers(ac);
                if(pcm){snd_pcm_drop(pcm);snd_pcm_prepare(pcm);swr_close(swr);swr_init(swr);}
                if(tempo){sonicDestroyStream(tempo);tempo=nullptr;setTempo(rate);}
                dropTo=1000LL*s;seeking=true;elapsed=s;startms=nowms()-wall(s*1000LL);guess=s*1000LL;
            }
            if(paused){auto t=nowms();while(paused&&!finish&&target<0)usleep(10000);startms+=nowms()-t;continue;}
            if(audioOnly&&music&&pcm){
                if(!listening){listening=true;report=-1;}
                pump(max(audioPos,dropTo)+55);
                if(audioEnd)break;
                if(audioPos>=0){
                    elapsed=int(audioPos/1000);
                    if(qa&&report!=elapsed/2){
                        report=elapsed/2;
                        fprintf(stderr,"audio-only pts=%lld video_pos=%lld audio_pos=%lld frames=%d\n",(long long)audioPos,(long long)stream.pos,(long long)sound.pos,displayed);
                    }
                }
                continue;
            }
            if(listening){
                listening=false;
                int64_t at=max<int64_t>(0,audioPos-75);
                if(av_seek_frame(ic,-1,(at+basepts)*1000,AVSEEK_FLAG_BACKWARD)<0){
                    say("画面恢复失败，请重新播放");break;
                }
                avcodec_flush_buffers(vc);
                dropTo=guess=at;seeking=true;startms=nowms()-wall(at);
                if(qa)fprintf(stderr,"video-resume pts=%lld\n",(long long)at);
            }
            int r=av_read_frame(ic,pk);
            if(r<0){
                eof=r==AVERROR_EOF&&(!ic->pb||ic->pb->error>=0||ic->pb->error==AVERROR_EOF);
                if(!finish&&stream.io&&ic->pb->error<0&&ic->pb->error!=AVERROR_EOF)say("网络中断，请点播放重试");
                else if(!finish&&!vc&&!stream.io&&!eof)say("音频读取中断");
                break;
            }
            if(pk->stream_index==vi){
                if(music){
                    auto pts=pk->dts==AV_NOPTS_VALUE?guess:av_rescale_q(pk->dts,ic->streams[vi]->time_base,{1,1000})-basepts;
                    pump(max(dropTo,pts)+75);
                }
                process(vc,pk,true);
            }
            else if(!music&&pk->stream_index==ai)process(ac,pk,false);
            av_packet_unref(pk);
        }
        if(!finish&&music&&!listening)pump(guess+70);
        if(!finish){if(vi>=0&&!listening)process(vc,nullptr,true);if(ai>=0)process(ac,nullptr,false);if(tempo){sonicFlushStream(tempo);drainTempo();}if(pcm)snd_pcm_drain(pcm);}
        if(!finish&&duration>0&&(!stream.io||ic->pb->error>=0||ic->pb->error==AVERROR_EOF))elapsed=duration.load();
        fprintf(stderr,"end: %d frames, %d s\n",displayed,elapsed.load());
    }
};
void start(const string&name,bool video){
    stop();detail.clear();path=name;finish=false;active=true;busy=true;elapsed=0;duration=0;frames=0;say("");
    worker=thread([video]{
        auto sep=path.rfind("https://",0)==0?path.find("\n\n\n"):string::npos;
        for(int attempt=0;attempt<2&&!finish;++attempt){
            Player p;
            string source=attempt?path.substr(sep+3):path.substr(0,sep);
            bool simulate=qa&&!attempt&&sep!=string::npos&&exists("/run/glass-test-360");
            bool opened=!simulate&&p.openfile(video,source);
            if(opened){
                p.run();
                if(!video&&!finish&&p.eof&&p.decodedSamples>0&&message().empty())endedAudio=true;
                if(finish||!p.stream.io||p.ic->pb->error>=0||p.ic->pb->error==AVERROR_EOF)break;
            }
            if(finish)break;
            if(attempt||sep==string::npos){if(message().empty())say("文件无法播放");break;}
            if(opened&&elapsed>0)target=elapsed.load();
            busy=true;say("正在切换至 360p");
            fprintf(stderr,"fallback 480p -> 360p%s\n",simulate?" (QA)":"");
            say("");
        }
        active=false;busy=false;level=0;
    });
}

static bool header(FILE*f,uint32_t size){
    uint32_t wav[]={0x46464952,36+size,0x45564157,0x20746d66,16,0x10001,48000,96000,0x100002,0x61746164,size};
    return !fseek(f,0,SEEK_SET)&&fwrite(wav,1,44,f)==44;
}
static int setupMic(snd_pcm_t*p){
    snd_pcm_hw_params_t* parms;snd_pcm_hw_params_alloca(&parms);
    if(snd_pcm_hw_params_any(p,parms)<0||
        snd_pcm_hw_params_set_access(p,parms,SND_PCM_ACCESS_RW_INTERLEAVED)<0||
        snd_pcm_hw_params_set_format(p,parms,SND_PCM_FORMAT_S32_LE)<0||
        snd_pcm_hw_params_set_channels(p,parms,2)<0||
        snd_pcm_hw_params_set_rate(p,parms,48000,0)<0||
        snd_pcm_hw_params_set_period_size(p,parms,1024,0)<0||
        snd_pcm_hw_params_set_buffer_size(p,parms,4096)<0||
        snd_pcm_hw_params(p,parms)<0)return -1;
    return snd_pcm_start(p);
}
void record(){
    stop();path.clear();say("");int fd=-1;
    char name[80];time_t t=time(nullptr);strftime(name,sizeof name,"/%Y%m%d-%H%M%S",localtime(&t));
    for(string root:{TF}){
        if((root==TF&&!mounted())||freemb(root)<4)continue;
        string dir=root+"/Media";mkdir(dir.c_str(),0755);dir+="/Recordings";mkdir(dir.c_str(),0755);
        for(int i=0;i<20;i++){
            string file=dir+name+(i?"-"+to_string(i):"")+".wav";
            fd=open(file.c_str(),O_EXCL|O_CREAT|O_RDWR|O_CLOEXEC,0600);
            if(fd>=0){path=file;break;}if(errno!=EEXIST)break;
        }
        if(fd>=0)break;
    }
    if(fd<0){say(mounted()?"TF 卡空间不足或只读":"请先插入 TF 卡");return;}
    elapsed=0;duration=0;finish=false;active=true;recording=true;
    worker=thread([fd]{
        FILE*f=fdopen(fd,"wb+");snd_pcm_t*p=nullptr;uint32_t size=0;
        if(!f||!header(f,0)||snd_pcm_open(&p,"hw:0,0",SND_PCM_STREAM_CAPTURE,SND_PCM_NONBLOCK)<0||
        setupMic(p)<0)say("无法开始录音");
        else{
            int32_t buf[1920];int16_t mono[960];int skip=12000;auto lastRead=nowms();
            while(!finish){
                int n=snd_pcm_readi(p,buf,960);
                if(nowms()-lastRead>1600){say("麦克风采样超时");break;}
                if(n==-EAGAIN||n==0){usleep(5000);continue;}
                if(n<0){if(snd_pcm_recover(p,n,1)<0){say("录音中断");break;}continue;}
                lastRead=nowms();if(skip>0){int cut=min(skip,n);skip-=cut;n-=cut;if(!n)continue;memmove(buf,buf+2*cut,n*8);}
                int peak=0;
                for(int i=0;i<n;i++){mono[i]=buf[i*2]>>16;peak=max(peak,abs(int(mono[i])));}
                level=peak;
                if(fwrite(mono,2,n,f)!=(size_t)n){say("存储写入失败");break;}
                size+=n*2;
                if(size/96000!=unsigned(elapsed.load())){
                    elapsed=size/96000;
                    if(size>2000000000||freemb(path)<2){say("已到存储上限");break;}
                }
            }
        }
        if(p){snd_pcm_drop(p);snd_pcm_close(p);}
        bool good=f&&size&&header(f,size)&&!fflush(f)&&!fsync(fd);
        if(f){if(fclose(f))good=false;}else close(fd);
        if(!good){unlink(path.c_str());if(message().empty())say("录音未保存");}
        fprintf(stderr,"record size=%u saved=%d\n",size,good);
        active=false;recording=false;level=0;
    });
}
}
