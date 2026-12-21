#include "ipc.hpp"
#include <grp.h>
#include <signal.h>
#include <thread>
#include <mutex>
#include <deque>
#include <cerrno>
#include <curl/curl.h>
#include <opus/opus.h>
#include <alsa/asoundlib.h>
#include "mihoyo/passport_login_flow.hpp"
#include "mihoyo/passport_token_resume.hpp"
#include "mihoyo/login_store.hpp"
#include "mihoyo/production_profile.hpp"
#include "mihoyo/rtc_session.hpp"
#include "mihoyo/sdk_device_fingerprint.hpp"
#include "mihoyo/touch_forward_policy.hpp"
#include "mihoyo/stream_quality_policy.hpp"
#include "webrtc/internal.hpp"
#include "app_paths.hpp"
#include "converter.inc"
using namespace std;
using namespace rkcloud;
using namespace cloudgenshin;
namespace opennow {
const string& AppHomePath(){static const string path="/dev/null";return path;}
void PrepareAppStorage(){}
}
static atomic_bool stopped{},startFlag{},keyframe{};
static Shared *buf;
namespace cloudgenshin { string GlassCloudDevice(){return string(buf->device);} }
static mutex events;
static deque<vector<input::TouchEvent>> touches;
static atomic_bool coin{},hd{},deviceConsent{},webGrant{};
static void sdkEvent(const char*event,int value){
    if constexpr(rail){
        string_view e=event;
        if(e=="GAME_SDK_LOGIN"||e=="GAME_SDK_LOGIN_LOCAL_DATA_INVALID"||
           e=="GAME_SDK_DEVICE_FINGERPRINT_PRESENT"||e=="GAME_SDK_REPORT_NET_1001_2"||
           e=="GAME_SDK_REPORT_FIRST_NONZERO_RETCODE"||e=="GAME_SDK_WILL_ENTER_GAME"||
           e=="GAME_SDK_SESSION_ENDED"||e=="GAME_SDK_LOGOUT"||e=="GAME_SDK_SWITCH_ROLE"||
           e=="GAME_SDK_LOGIN_METADATA_PRESENT"||e=="GAME_SDK_LOGIN_COMBO_ID_PRESENT"||
           e=="GAME_SDK_LOGIN_ACCOUNT_TYPE_PRESENT"||e=="GAME_SDK_LOGIN_CHANNEL_TOKEN_PRESENT")
            emit(3,"D "+string(e)+" "+to_string(value));
    }
}
static void progress(const string&ev,int code,long http){
    if(ev.size()>62||ev.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")!=string::npos)return;
    if(ev=="QUEUE_TOTAL_LENGTH"||ev=="QUEUE_BRANCH_LENGTH")return;
    emit(3,"S "+ev+" "+to_string(code)+" "+to_string(http));

}
static void listenUI(){
    cloudgenshin::touch::TouchTracker tracker;
    while(!stopped){
        char b[128]{};int n=recv(3,b,sizeof(b)-1,0);
        if(n<=0||b[0]=='X'){stopped=true;break;}
        if(rail&&n==2&&b[0]=='I'){deviceConsent=b[1]=='1';continue;}
        if(rail&&n==2&&b[0]=='W'&&!startFlag){webGrant=b[1]=='1';continue;}
        if(n==2&&(b[0]=='G'||b[0]=='P')&&(b[1]=='0'||b[1]=='1')){
            coin=b[0]=='P';hd=b[1]=='1';startFlag=true;continue;}
        if(n==sizeof(Contacts)&&b[0]=='M'){
            Contacts msg;memcpy(&msg,b,sizeof(msg));
            if(msg.count>5)continue;
            vector<cloudgenshin::touch::Contact> frame;
            for(unsigned i=0;i<msg.count;++i){
                auto&p=msg.pt[i];
                frame.push_back({p.id,clamp(p.x/10000.,0.,1.),clamp(p.y/10000.,0.,1.)});
            }
            buf->fingers=max(buf->fingers.load(),unsigned(msg.count));
            auto changes=tracker.update(frame);
            if(!changes.empty()){
                lock_guard lock(events);
                if(touches.size()>=64){stopped=true;break;}
                touches.push_back(move(changes));
            }
            continue;
        }
        int a,x,y;
        if(sscanf(b,"T %d %d %d",&a,&x,&y)==3&&a>=0&&a<=2){
            lock_guard lock(events);
            if(touches.size()>48)touches.clear();
            touches.push_back({{0,(unsigned)a,clamp(x/10000.,0.,1.),clamp(y/10000.,0.,1.),true}});
        }
    }
}
static int freeKB(){
    FILE*f=fopen("/proc/meminfo","r");char s[160];int value=0;
    if(f){while(fgets(s,sizeof s,f))if(sscanf(s,"MemAvailable: %d",&value)==1)break;fclose(f);}
    return value;
}
struct Playback{
    atomic<bool> end{};
    atomic<unsigned> rendered{},audioCount{},bytes{};
    mutex mx;
    deque<vector<uint8_t>> q;
    bool needIdr=true;
    thread th;
    OpusDecoder*opus=nullptr;
    snd_pcm_t*pcm=nullptr;
    struct Sound {uint16_t seq;uint32_t ts;vector<uint8_t> data;};
    thread soundThread;
    mutex am;
    deque<Sound> pending;
    void audio(const PeerAudioPacket&p){
        if(p.size==0||p.size>4000)return;
        lock_guard lock(am);
        if(pending.size()>=10){pending.pop_front();++buf->audioDrop;}
        auto it=pending.begin();
        while(it!=pending.end()&&int16_t(p.sequence-it->seq)>0)++it;
        if(it==pending.end()||it->seq!=p.sequence)
            pending.insert(it,{p.sequence,p.timestamp,vector<uint8_t>(p.data,p.data+p.size)});
    }
    void playAudio(){
        int err=0;
        opus=opus_decoder_create(48000,2,&err);
        if(!opus)return;
        int16_t samples[5760*2];
        int lastSamples=960;uint32_t expected=0;bool valid=false;
        bool sync=false;
        uint16_t next=0;
        int64_t last=0;
        while(!end&&!stopped){
            Sound pkt{};
            bool conceal=false;
            {
                lock_guard lock(am);
                if(!sync&&pending.size()>=3){next=pending.front().seq;sync=true;}
                if(sync&&!pending.empty()){
                    auto gap=int16_t(pending.front().seq-next);
                    if(gap<0&&gap>-512){pending.pop_front();continue;}
                    if(gap>0&&gap<=3&&pending.size()<5){
                        conceal=true;++buf->concealed;
                    }else{
                        pkt=move(pending.front());pending.pop_front();next=pkt.seq;
                    }
                    ++next;
                }
            }
            if(!conceal&&pkt.data.empty()){
                if(sync&&clockms()-last>100)sync=false;
                usleep(1800);continue;
            }
            if(!pcm){
                if(snd_pcm_open(&pcm,"default",SND_PCM_STREAM_PLAYBACK,SND_PCM_NONBLOCK)<0 ||
                   snd_pcm_set_params(pcm,SND_PCM_FORMAT_S16_LE,SND_PCM_ACCESS_RW_INTERLEAVED,2,48000,1,78000)<0)return;
            }
            int n=opus_decode(opus,conceal?nullptr:pkt.data.data(),pkt.data.size(),samples,conceal?lastSamples:5760,0);
            if(n<=0){++buf->audioDrop;continue;}
            if(!conceal){
                if(valid&&pkt.ts!=expected)++buf->rateError;
                valid=true;expected=pkt.ts;
            }
            expected+=n;lastSamples=n;
            // Board has one speaker. Downmix and leave ~6 dB peak headroom.
            unsigned clipped=0;
            for(int j=0;j<n;++j){
                int l=samples[2*j],r=samples[2*j+1];
                if(abs(l)>32760||abs(r)>32760)++clipped;
                samples[2*j]=samples[2*j+1]=(l+r)/4;
            }
            buf->samples+=n;buf->saturated+=clipped;
            int pos=0;last=clockms();
            while(pos<n&&!end&&!stopped&&clockms()-last<150){
                auto r=snd_pcm_writei(pcm,samples+2*pos,n-pos);
                if(r>0){pos+=r;continue;}
                if(r==0||r==-EAGAIN||r==-EINTR){snd_pcm_wait(pcm,8);continue;}
                if(r==-EPIPE){++buf->xrun;snd_pcm_prepare(pcm);continue;}
                return;
            }
            if(pos==n){++audioCount;++buf->audio;}else ++buf->audioDrop;
        }
    }
    void damage(){
        ++buf->damage;lock_guard lock(mx);q.clear();needIdr=true;keyframe=true;
    }
    void video(const PeerVideoPacket&p){
        if(!p.size||p.size>1500000)return;
        ++buf->received;bytes+=p.size;
        lock_guard lock(mx);
        if(q.size()>=9){++buf->overrun;q.clear();needIdr=true;keyframe=true;}
        if(needIdr&&!opennow::webrtc::internal::ContainsH264Idr(p.data,p.size))return;
        needIdr=false;q.emplace_back(p.data,p.data+p.size);
    }
    void decode(){
        av::orientation=2;
        auto codec=avcodec_find_decoder(AV_CODEC_ID_H264);
        auto c=avcodec_alloc_context3(codec);
        if(!c){stopped=true;return;}
        c->max_pixels=1920*1088;c->thread_count=3;
        // 360p fits in one frame period. Avoid holding two frames for frame threading.
        c->thread_type=hd?FF_THREAD_FRAME:FF_THREAD_SLICE;
        if(!hd)c->flags|=AV_CODEC_FLAG_LOW_DELAY;
        // FFmpeg 4.4 disables frame threading when LOW_DELAY is set.
        c->skip_loop_filter=AVDISCARD_ALL;
        if(avcodec_open2(c,codec,nullptr)<0){avcodec_free_context(&c);stopped=true;return;}
        buf->lanes=c->thread_count;
        AVFrame*f=av_frame_alloc();AVPacket*p=av_packet_alloc();
        if(!f||!p){av_frame_free(&f);av_packet_free(&p);avcodec_free_context(&c);stopped=true;return;}
        Convert conv;Bitmap b;
        int lastSlot=0;
        while(!end&&!stopped){
            vector<uint8_t> packet;int depth=0;
            {lock_guard lock(mx);if(!q.empty()){packet=move(q.front());q.pop_front();depth=q.size();}}
            if(packet.empty()){usleep(1600);continue;}
            if(av_new_packet(p,packet.size())<0){stopped=true;break;}
            memcpy(p->data,packet.data(),packet.size());
            c->skip_frame=depth>3?AVDISCARD_NONREF:AVDISCARD_DEFAULT;
            int status=avcodec_send_packet(c,p);av_packet_unref(p);
            if(status<0){++buf->errors;keyframe=true;continue;}
            while(avcodec_receive_frame(c,f)>=0){
                ++buf->decoded;buf->width=f->width;buf->height=f->height;
                if((depth<3||buf->decoded.load()%3==0)&&conv.rgb(f,b)&&b.pix.size()<=480*854){
                    int i=(lastSlot+1)%3;
                    while(i==buf->held.load()||i==buf->ready.load())i=(i+1)%3;
                    Frame& target=buf->frame[i];target.width=b.d.header.w;target.height=b.d.header.h;
                    memcpy(target.argb,b.pix.data(),b.pix.size()*4);
                    lastSlot=i;buf->ready=i;++buf->published;buf->rga=conv.logged&&conv.hw;
                    if(++rendered==1)emit(3,"F "+to_string(f->width)+" "+to_string(f->height));
                }
                av_frame_unref(f);
            }
        }
        av_frame_free(&f);av_packet_free(&p);avcodec_free_context(&c);
    }
    ~Playback(){end=true;if(soundThread.joinable())soundThread.join();if(th.joinable())th.join();if(pcm){snd_pcm_drop(pcm);snd_pcm_close(pcm);}if(opus)opus_decoder_destroy(opus);}
};
static void stream(dispatch::SdkStartGameParams& p,Authorization&a,string fp){
    if(!p.game_server_wss_url.starts_with("wss://")){progress("NO_SECURE_SIGNALING",0,0);return;}
    Playback media;
    sdk::BridgeContext bridge;
    bridge.device_fingerprint=move(fp);
    bridge.cps="android_mihoyo";bridge.game_token=p.game_token;bridge.account_id=a.account_id;
    bridge.device_id=a.device.device_id;bridge.app_id=a.combo.app_id;bridge.channel_id=a.combo.channel_id;
    bridge.channel_token=a.channel_token;bridge.open_id=a.combo.open_id;
    bridge.combo_token=a.combo.combo_token;bridge.sdk_login_data=a.combo.sdk_login_data;
    bridge.on_session_end=[]{stopped=true;};
    auto &profile=*FindGameProfile(gameId);
    rtc::Session session(p.game_server_wss_url,
        {p.game_token,a.account_id,string(profile.sdk_version),p.sid,p.pod_id,9},{},
        {.video=[&](const PeerVideoPacket&pkt){media.video(pkt);},
         .video_damage=[&](const PeerVideoDamage&){media.damage();},
         .audio=[&](const PeerAudioPacket&pkt){media.audio(pkt);},
         .state=[](PeerConnectionState s){progress("RTC_STATE",int(s),0);},
         .authenticated=[](auto const&){progress("GAME_AUTH_OK",0,0);},
         .auth_rejected=[](int n){progress("GAME_AUTH_REJECTED",n,0);stopped=true;},
         .candidate_event=sdkEvent,
         .decoded_frames=[&](){return uint64_t(media.rendered.load());}},
         p.additional_game_server_wss_urls,rtc::DispatchRoutes(p),chrono::steady_clock::now,
         rtc::WebControlRoutes(p),move(bridge));
    progress("SIGNALING",0,0);
    if(!session.start(&stopped)){progress(session.last_error_event(),0,0);return;}
    media.th=thread([&]{media.decode();});
    media.soundThread=thread([&]{media.playAudio();});
    int64_t first=clockms(),lastFrame=first,check=first,req=0;
    unsigned prev=0;bool prefs=false,retuned=false;
    while(!stopped&&session.is_running()){
        session.poll();
        auto t=clockms();
        if(session.is_authenticated()&&!prefs){
            session.set_graphics_mode(2);session.set_fps(30);session.set_bitrate_range(3000,3000);
            session.send_device_info(hd?852:640,hd?480:360);prefs=true;
        }
        if(prefs&&!retuned&&media.rendered>5){
            retuned=session.set_fps(30);session.set_bitrate_range(3000,3000);
        }
        deque<vector<input::TouchEvent>> list;
        {lock_guard lock(events);list.swap(touches);}
        for(auto&e:list)if(session.send_touch(e))buf->touches+=e.size();
        if(t-req>=850&&keyframe.exchange(false)){req=t;session.request_keyframe();}
        if(t-check>=1000){
            PeerTransportStats net{};
            if(session.transport_stats(&net)){
                buf->udp=net.udp_datagrams_received;buf->rtp=net.rtp_completed;
                buf->rejected=net.rtp_payload_rejected+net.rtp_ssrc_rejected;
                buf->audioRx=net.rtp_audio_routed;
                buf->invalid=net.rtp_decrypt_failures;
            }
            PeerVideoRtpStats stats{};
            if(session.video_rtp_stats(&stats)){
                buf->packets=stats.packets_received;buf->gaps=stats.sequence_gaps;
                buf->skips=stats.forced_sequence_skips;buf->late=stats.late_packets_dropped;
                buf->recovered=stats.nack_recovered_packets;
            }
            buf->bitrate=media.bytes.exchange(0)*8ULL/(t-check);
            auto n=media.rendered.load();
            if(n>prev){lastFrame=t;emit(3,"V "+to_string((n-prev)*1000/(t-check))+" "+to_string(media.audioCount.load()));}
            if(t-lastFrame>1500)keyframe=true;
            if(t-lastFrame>(n?14000:35000)){progress("NO_PICTURE",0,0);break;}
            if(freeKB()<12500){progress("LOW_MEMORY",0,0);break;}
            check=t;prev=n;
        }
        usleep(1500);
    }
    string reason=(!stopped&&!session.is_running())?session.last_error_event():"";
    session.stop();
    if(!reason.empty())progress(reason,0,0);
}
static void flow(bool resume){
    auto&profile=*FindGameProfile(gameId);
    optional<Authorization> a;
    if(resume){
        auto stored=login_store::Load(vault,profile);
        if(!stored.authorization){progress("SAVED_LOGIN_UNREADABLE",0,0);return;}
        // Validate only through the normal server check. On expiry require QR.
        optional<Authorization> refreshed;
        auto result=ResumeLogin(profile,*stored.authorization,stopped,progress,rail?&refreshed:nullptr);
        if(result!=ResumeStatus::Valid||stopped)return;
        if(refreshed){
            if(!login_store::Save(vault,profile,*refreshed))progress("REFRESH_SAVE_FAILED",0,0);
            a=move(refreshed);
        }else a=move(stored.authorization);
    }else a=LoginPassport(profile,stopped,[](const string&s){
        if(s.empty()){emit(3,"C");return;} // upstream clears QR on both confirmation and cleanup
        if(s.starts_with("https://user.mihoyo.com/")&&s.size()<1300)emit(3,"Q "+s);else {progress("QR_URL_REJECTED",0,0);stopped=true;}
    },progress);
    if(!a||stopped)return;
    bool remembered=resume||login_store::Save(vault,profile,*a);
    startFlag=false;emit(3,resume?"AR":remembered?"AS":"AN");
    auto end=clockms()+180000;
    while(!stopped&&!startFlag&&clockms()<end)usleep(25000);
    if(stopped)return;
    if(!startFlag){progress("START_EXPIRED",0,0);return;}
    string fp;
    if(rail&&deviceConsent){
        auto issued=FetchSdkDeviceFingerprint(profile,a->device,stopped,progress);
        if(stopped||!issued)return;
        fp=move(*issued);
    }
    // Optional one-session Passport grant for the game SDK only. Finish
    // verification before requesting a queue, and keep the vault unchanged.
    optional<Authorization> sdkGrant;
    if constexpr(rail){
        if(webGrant){
            if(a->passport_mid.empty()){progress("RAIL_WEB_UNAVAILABLE",0,0);return;}
            progress("RAIL_WEB_START",0,0);
            bool verify=false;
            sdkGrant=ResumePassportFromAccount(profile,*a,stopped,[&](const string& ev,int c,long h){
                if(ev=="GAME_WEB_RESUME_VERIFICATION_REQUIRED")verify=true;
                progress(ev,c,h);
            });
            if(stopped)return;
            if(verify||!sdkGrant){
                progress(verify?"RAIL_WEB_VERIFICATION_REQUIRED":"RAIL_WEB_FAILED",0,0);return;
            }
            if(sdkGrant->account_id!=a->account_id||sdkGrant->passport_mid!=a->passport_mid||
               sdkGrant->device.device_id!=a->device.device_id||sdkGrant->combo.open_id!=a->combo.open_id||
               sdkGrant->combo.app_id!=a->combo.app_id||sdkGrant->combo.channel_id!=a->combo.channel_id||
               sdkGrant->combo.combo_token.empty()||sdkGrant->channel_token.empty()){
                progress("RAIL_WEB_MISMATCH",0,0);return;
            }
            progress("RAIL_WEB_READY",0,0);
        }
    }
    if(stopped)return;
    auto game=Launch(profile,*a,stopped,progress,{true,coin.load(),hd.load()});
    if(game&&!stopped)stream(*game,sdkGrant?*sdkGrant:*a,move(fp));
}
int main(int argc,char**argv){
    signal(SIGPIPE,SIG_IGN);prctl(PR_SET_PDEATHSIG,SIGTERM);
    rlimit core={0,0};setrlimit(RLIMIT_CORE,&core);
    heap=open("/dev/dma_heap/linux,cma",O_RDWR|O_CLOEXEC);
    umask(0077);
    gid_t g[]={28,29};
    if(setgroups(2,g)||setgid(vaultUid)||setuid(vaultUid)||prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0))return 2;
    prctl(PR_SET_DUMPABLE,0);prctl(PR_SET_PDEATHSIG,SIGTERM);
    if(curl_global_init(CURL_GLOBAL_DEFAULT)!=CURLE_OK)return 3;
    av_log_set_level(AV_LOG_QUIET);
    const auto* selected=FindGameProfile(gameId);
    if(!selected||selected->app_id!=(rail?8u:4u)||selected->game_biz!=(rail?"hkrpg_cn":"hk4e_cn"))return 5;
    if(argc==2&&string(argv[1])=="check"){
        if constexpr(rail)printf("game=%s app=%u uid=%u ",gameId,selected->app_id,unsigned(getuid()));
        opennow::webrtc::PeerRuntime peer;
        printf("ready=%d opus=%s h264=%d heap=%d available=%d\n",int(selected->id==gameId),
            opus_get_version_string(),!!avcodec_find_decoder(AV_CODEC_ID_H264),heap>=0,freeKB());return 0;
    }
    buf=(Shared*)mmap(nullptr,sizeof(Shared),PROT_READ|PROT_WRITE,MAP_SHARED,4,0);
    if(buf==MAP_FAILED)return 4;
    thread inputThread(listenUI);
    try{flow(argc==2&&string(argv[1])=="resume");}catch(...){progress("CLIENT_ERROR",0,0);}
    stopped=true;emit(3,"E");shutdown(3,SHUT_RDWR);inputThread.join();return 0;
}
