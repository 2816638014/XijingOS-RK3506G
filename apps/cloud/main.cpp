#include "glass.h"
#include "port/ipc.hpp"
#include "port/wlan.hpp"
#include "lib/qrcodegen.h"
#include <sys/syscall.h>
#include <signal.h>
#include <cerrno>
using namespace std;
using namespace rkcloud;
namespace {
const glass_host* host;
WifiLatency wifi;
using Obj=lv_obj_t*;
enum State { IDLE,LOGIN,QR,AUTHORIZED,WAIT,PLAY,EXITING,FAILED,PROBE };
State state=IDLE;
Obj overlay=nullptr,screen=nullptr;
lv_timer_t*timer;
pid_t pid=0;
Shared*sh=nullptr;
int fd=-1,cmd=0;
bool active=true,quick=false,hd=false,restored=false,saved=false,forget=false;
constexpr auto consentPath="/userdata/.glass-rail-device-ok";
bool deviceService=false,webGrant=false;
void railNote(const char*msg,bool fresh=false){
    if constexpr(rail){
        int d=open("/run/glass-rail.sdk",O_WRONLY|O_NOFOLLOW|O_CLOEXEC|O_CREAT|(fresh?O_TRUNC:O_APPEND),0600);
        if(d>=0){if(lseek(d,0,SEEK_END)<4096)dprintf(d,"%s\n",msg);close(d);}
    }
}
bool vaultReady(){
    if(mkdir(vault,0700)&&errno!=EEXIST)return false;
    int d=open(vault,O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC|O_RDONLY);
    if(d<0)return false;
    struct stat st{};
    bool ok=fstat(d,&st)==0&&(st.st_uid==0||st.st_uid==vaultUid)&&
            (st.st_uid==vaultUid||!fchown(d,vaultUid,vaultUid))&&!fchmod(d,0700);
    close(d);return ok;
}
bool remembered(){
    auto exists=[](const char*name){return access((string(vault)+"/cloudgenshin-login."+name).c_str(),F_OK)==0;};
    return !exists("disabled")&&(exists("vault")||exists("vault.bak"));
}
bool clearLogin(){
    // Clear only this client's saved grant after the worker is gone.
    int d=open(vault,O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC|O_RDONLY);
    if(d<0)return errno==ENOENT;
    bool ok=true;
    for(auto kind:{"key","vault"})for(auto ext:{"",".tmp",".bak"}){
        auto file=string("cloudgenshin-login.")+kind+ext;
        if(unlinkat(d,file.c_str(),0)&&errno!=ENOENT)ok=false;
    }
    if(fsync(d)<0)ok=false;
    close(d);return ok;
}
int64_t stopTime=0;
string title,code,detail;
lv_image_dsc_t qr{},video{};
vector<uint32_t> pixels;
int frameIndex=-1;
Obj dots[5]{},indicator=nullptr;
unsigned peak=0;
bool probePending=false;
void closeScreen(){
    if(overlay)lv_obj_delete(overlay);
    overlay=screen=nullptr;
}
Obj box(Obj parent,int x,int y,int w,int h,int bg,int opacity=240,int rad=28){
    auto o=lv_obj_create(parent);lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(o,w,h);lv_obj_set_pos(o,x,y);lv_obj_set_style_radius(o,rad,0);
    lv_obj_set_style_bg_color(o,lv_color_hex(bg),0);lv_obj_set_style_bg_opa(o,opacity,0);return o;
}
void text(int y,int size,string s,int ink=0xffffff){
    auto l=lv_label_create(host->root);lv_obj_remove_style_all(l);
    lv_obj_set_style_text_font(l,host->font(size),0);lv_obj_set_pos(l,28,y);lv_obj_set_width(l,424);
    lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_style_text_color(l,lv_color_hex(ink),0);lv_label_set_text(l,s.c_str());
}
void button(int y,string s,int action,bool primary){
    auto o=box(host->root,58,y,364,67,primary?(rail?0x5653b2:0x2b7fc6):(rail?0x323859:0x31445f));
    lv_obj_add_flag(o,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(o,120,LV_STATE_PRESSED);
    lv_obj_add_event_cb(o,[](lv_event_t*e){cmd=(intptr_t)lv_event_get_user_data(e);},LV_EVENT_CLICKED,(void*)(intptr_t)action);
    text(y+15,22,s);
}
void draw(){
    lv_obj_clean(host->root);
    box(host->root,18,4,444,659,rail?0x121832:0x111e38,rail?245:221,38);
    if constexpr(rail){
        for(int i=0;i<14;++i){
            int x=i%2?431+(i*7)%18:30+(i*7)%18,y=50+i*43;
            int a=i%4?3:5;
            box(host->root,x,y,a,a,i%4?0xadc7ff:0xffdda5,175,3);
        }
        text(30,18,"云星铁    /    独立串流实验版",0xffdfa8);
    }else text(30,18,"RK3506    /    原生串流实验版",0x94d7ff);
    if(state==QR){
        text(70,23,title);
        auto o=lv_image_create(host->root);lv_image_set_src(o,&qr);lv_obj_set_pos(o,240-qr.header.w/2,302-qr.header.h/2);
        text(493,18,"用米游社扫码，核对官方登录页面");
        text(532,16,"仅限测试账号  ·  请勿分享二维码",0xf6c68f);
        button(577,"取消登录",3,false);return;
    }
    text(state==AUTHORIZED?75:117,30,state==IDLE?(rail?"云·星穹铁道":"云端游戏"):state==AUTHORIZED?(restored?"已恢复登录":"扫码成功"):state==FAILED?"未能继续":state==EXITING?"正在断开":state==LOGIN?"正在登录":"连接云端");
    if(state==IDLE){
        text(194,21,"非官方客户端  ·  仅建议测试账号",0xffd396);
        text(250,19,rail?"单独扫码，授权仅在本机加密保存":"扫码后本机加密保存登录授权");
        text(292,19,"退出即断开串流，保留登录状态");
        text(337,19,"扫码后需要手动确认才会开始排队");
        text(406,18,"防误触已开启  ·  短按电源键退出",0xb8cff0);
        button(485,remembered()?"恢复上次登录":"扫码登录",1,true);button(571,"多点触摸自检",7,false);
    }else if(state==AUTHORIZED){
        text(126,20,"进入游戏将消耗账号云游戏时长",0xffd396);
        text(202,16,saved?"短按电源键退出并保留登录":"本机保存失败，退出后需重新扫码",0xb8cff0);
        text(166,18,quick?(rail?"已选快速队列，可能消耗余额":"已选快速队列，可能消耗米云币"):"默认普通队列，可选快速队列");
        
        button(rail?230:243,hd?"画质  480p  ·  点此切换":"画质  360p  ·  点此切换",6,false);
        button(rail?302:326,quick?"确认使用快速队列":"确认使用普通队列",2,true);
        button(rail?374:409,quick?"改用普通队列":"选择快速队列",5,false);
        if constexpr(rail){
            button(446,deviceService?"官方设备服务  ·  已开启":"官方设备服务  ·  已关闭",9,false);
            button(518,webGrant?"本次独立网页授权  ·  开":"本次独立网页授权  ·  关",10,false);
        }
        else button(492,"多点触摸自检",7,false);
        button(rail?590:575,"退出并清除登录",8,false);
    }else{
        text(230,22,title);text(311,17,detail,0xc9ddf5);
        if(state==FAILED){button(410,remembered()?"重试恢复登录":"重新扫码",1,true);
            if(remembered())button(492,"清除本机登录",8,false);
            button(574,"返回",3,false);}
        else if(state!=EXITING)button(544,"取消并断开",3,false);
    }
}
void say(string s,string d=""){title=s;detail=d;draw();}
void stop(){
    closeScreen();cmd=0;code.clear();fill(pixels.begin(),pixels.end(),0);
    if(pid>0){
        if(state!=EXITING){emit(fd,"X");stopTime=clockms();state=EXITING;say("正在结束本次会话");}
    }else{state=IDLE;say("");}
}
void dispose(){
    wifi.stop();
    closeScreen();
    if(sh)munmap(sh,sizeof(*sh));
    sh=nullptr;frameIndex=-1;
    if(fd>=0)close(fd);
    fd=-1;pid=0;
}
// Stable, local per-installation UUID. Never copy device IDs from another client.
bool loadDevice(char (&id)[37]){
    const char *file=devicePath;
    auto readID=[&](const char*path){
        int d=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
        if(d<0)return false;
        bool ok=read(d,id,36)==36;close(d);
        if(!ok)return false;
        for(int i=0;i<36;++i){
            bool dash=i==8||i==13||i==18||i==23;
            if(dash?id[i]!='-':(!id[i]||!strchr("0123456789abcdef",id[i])))return false;
        }
        id[36]=0;return true;
    };
    if(readID(file))return true;
    if(!readID("/proc/sys/kernel/random/uuid"))return false;
    int d=open(file,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
    if(d<0)return false;
    bool ok=write(d,id,36)==36&&fsync(d)==0;close(d);
    if(!ok)unlink(file);
    return ok;
}
bool launch(){
    if(!vaultReady())return false;
    bool resume=remembered();
    saved=restored=webGrant=false;
    string file=string(host->assets)+"/worker";
    if(chmod(file.c_str(),0700))return false;
    int mem=syscall(SYS_memfd_create,"rkstream",0);
    if(mem<0)return false;
    if(ftruncate(mem,sizeof(Shared))){close(mem);return false;}
    void*m=mmap(nullptr,sizeof(Shared),PROT_READ|PROT_WRITE,MAP_SHARED,mem,0);
    if(m==MAP_FAILED){close(mem);return false;}
    sh=new(m) Shared;
    if(!loadDevice(sh->device)){dispose();close(mem);return false;}
    int p[2];if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,p)){dispose();close(mem);return false;}
    fd=p[0];
    auto child=fork();
    if(child==0){
        prctl(PR_SET_PDEATHSIG,SIGTERM);
        int a=fcntl(p[1],F_DUPFD,12),b=fcntl(mem,F_DUPFD,12),n=open("/dev/null",O_RDWR);
        if(a<0||b<0||n<0)_exit(1);
        for(int i=0;i<3;i++)if(dup2(n,i)<0)_exit(1);
        if(dup2(a,3)<0||dup2(b,4)<0)_exit(1);
        if(syscall(SYS_close_range,5U,~0U,0)<0)for(int i=5;i<4096;i++)close(i);
        execl(file.c_str(),rail?"rk-rail":"rk-cloud",resume?"resume":"scan",(char*)nullptr);_exit(8);
    }
    close(p[1]);close(mem);
    if(child<0){dispose();return false;}
    quick=false;hd=false;
    pid=child;code.clear();state=LOGIN;say(resume?"正在恢复上次登录":"正在请求米哈游登录码");return true;
}
void makeQR(const char*s){
    constexpr int v=26;
    uint8_t a[qrcodegen_BUFFER_LEN_FOR_VERSION(v)],b[sizeof a];
    if(!qrcodegen_encodeText(s,a,b,qrcodegen_Ecc_LOW,1,v,qrcodegen_Mask_AUTO,true)){stop();return;}
    int n=qrcodegen_getSize(b),z=354/(n+8),w=(n+8)*z;
    pixels.assign(w*w,0xffffffff);
    for(int y=0;y<n;y++)for(int x=0;x<n;x++)if(qrcodegen_getModule(b,x,y))
        for(int i=0;i<z;i++)fill_n(&pixels[((y+4)*z+i)*w+(x+4)*z],z,0xff091224);
    qr.header.magic=LV_IMAGE_HEADER_MAGIC;qr.header.cf=LV_COLOR_FORMAT_XRGB8888;
    qr.header.w=w;qr.header.h=w;qr.header.stride=w*4;qr.data_size=w*w*4;qr.data=(uint8_t*)pixels.data();
    state=QR;say("请扫码登录");
}
void touch(lv_event_t*e){
    auto type=lv_event_get_code(e);
    if(type!=LV_EVENT_PRESSED&&type!=LV_EVENT_PRESSING&&type!=LV_EVENT_RELEASED&&type!=LV_EVENT_PRESS_LOST)return;
    auto in=lv_indev_active();if(!in||!video.header.w)return;
    lv_point_t p;lv_indev_get_point(in,&p);
    int x=(p.y-(854-video.header.h)/2)*10000/video.header.h;
    int y=10000-(p.x-(480-video.header.w)/2)*10000/video.header.w;
    int a=type==LV_EVENT_PRESSED?0:type==LV_EVENT_PRESSING?2:1;
    static int u=-1,v=-1;if(a==2&&x==u&&y==v)return;
    u=x;v=y;emit(fd,"T "+to_string(a)+" "+to_string(x)+" "+to_string(y));
}
void present(){
    int i=sh->ready.load();
    if(i<0||i>2||i==frameIndex)return;
    sh->held=i;
    if(sh->ready.load()!=i){sh->held=frameIndex;return;}
    auto&f=sh->frame[i];int w=f.width,h=f.height;
    if(w<1||w>480||h<1||h>854||w*h>480*854){stop();return;}
    if(!overlay){
        overlay=box(lv_layer_top(),0,0,480,854,0,255,0);screen=lv_image_create(overlay);
        lv_obj_add_flag(overlay,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_PRESS_LOCK);
        lv_obj_add_event_cb(overlay,touch,LV_EVENT_ALL,nullptr);
        lv_obj_remove_flag(screen,LV_OBJ_FLAG_CLICKABLE);
    }
    frameIndex=i;state=PLAY;++sh->shown;
    video.header.magic=LV_IMAGE_HEADER_MAGIC;video.header.cf=LV_COLOR_FORMAT_XRGB8888;
    video.header.w=w;video.header.h=h;video.header.stride=w*4;video.data_size=w*h*4;video.data=(const uint8_t*)f.argb;
    lv_image_set_src(screen,&video);lv_obj_set_pos(screen,(480-w)/2,(854-h)/2);lv_obj_invalidate(screen);
}
void health(const char* s){
    int out=open(statusPath,O_CREAT|O_TRUNC|O_CLOEXEC|O_WRONLY|O_NOFOLLOW,0600);
    if(out>=0){dprintf(out,"%s\n",s);close(out);}
}
void report(){
    if(!sh)return;
    char line[600];
    snprintf(line,sizeof line,"t=%lld w=%u h=%u rx=%u dec=%u pub=%u ui=%u audio=%u loss=%u over=%u error=%u rga=%u threads=%u touch=%u quick=%u pkt=%u gaps=%u skips=%u repaired=%u late=%u kbps=%u udp=%u rtp=%u reject=%u invalid=%u arx=%u plc=%u adrop=%u xrun=%u fingers=%u samples=%u clip=%u timing=%u",
        (long long)clockms(),sh->width.load(),sh->height.load(),sh->received.load(),sh->decoded.load(),
        sh->published.load(),sh->shown.load(),sh->audio.load(),sh->damage.load(),sh->overrun.load(),
        sh->errors.load(),sh->rga.load(),sh->lanes.load(),sh->touches.load(),unsigned(quick),sh->packets.load(),
        sh->gaps.load(),sh->skips.load(),sh->recovered.load(),sh->late.load(),sh->bitrate.load(),
        sh->udp.load(),sh->rtp.load(),sh->rejected.load(),sh->invalid.load(),sh->audioRx.load(),
        sh->concealed.load(),sh->audioDrop.load(),sh->xrun.load(),sh->fingers.load(),sh->samples.load(),sh->saturated.load(),sh->rateError.load());
    int out=open(statsPath,O_CREAT|O_TRUNC|O_CLOEXEC|O_WRONLY|O_NOFOLLOW,0600);
    if(out>=0){dprintf(out,"%s\n",line);close(out);}
}
void process(char*b){
    if(state==EXITING)return;
    if(!strncmp(b,"Q https://user.mihoyo.com/",26)){makeQR(b+2);health("QR_READY");return;}
    if(b[0]=='C'){
        if(state==QR){state=LOGIN;say("正在核验本次授权");}
        fill(pixels.begin(),pixels.end(),0);return;
    }
    if(rail&&b[0]=='D'&&b[1]==' '){railNote(b+2);return;}
    if(b[0]=='A'){restored=b[1]=='R';saved=b[1]!='N';quick=false;hd=false;state=AUTHORIZED;health(restored?"RESTORED_WAITING_FOR_START":saved?"SAVED_WAITING_FOR_START":"TEMP_WAITING_FOR_START");say("");return;}
    if(b[0]=='F'||b[0]=='V'){
        int x,y;if(sscanf(b+1,"%d %d",&x,&y)==2)health((string(1,*b)+" "+to_string(x)+" "+to_string(y)).c_str());
        return;
    }
    if(b[0]!='S')return;
    char e[72];int c,h;
    if(sscanf(b,"S %70s %d %d",e,&c,&h)!=3)return;
    string k=e;
    if(k=="SIGNALING")wifi.start();
    if(k=="QR_WAITING"||k=="QUEUE_LEFT")return;
    if(k.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")!=string::npos)return;
    code=k+"  "+to_string(c)+" / "+to_string(h);
    health(code.c_str());
    if(rail&&(k.rfind("SDK_DEVICE_FP_",0)==0||k.rfind("GAME_WEB_RESUME_",0)==0||k.rfind("RAIL_WEB_",0)==0||k=="GAME_AUTH_OK"||k=="GAME_SDK_SESSION_ENDED"))railNote(code.c_str());
    if(rail&&k=="RAIL_WEB_START"){say("核验本次游戏授权","尚未排队，可取消");return;}
    if(rail&&k=="RAIL_WEB_READY"){say("授权已确认，正在申请队列");return;}
    if(k=="SDK_DEVICE_FP_FETCHING"){say("正在连接官方设备服务");return;}
    if(k=="QR_SCANNED_CONFIRM_ON_PHONE"){say("请在手机上确认");return;}
    if(k=="PASSPORT_QR_CONFIRMED"){state=LOGIN;say("正在核验本次授权");fill(pixels.begin(),pixels.end(),0);return;}
    if(k=="QUEUED_POSITION")say(c>=0?"队列位置  "+to_string(c):"正在排队",quick?"快速队列  ·  可随时取消":"普通队列  ·  可随时取消");
    else if(k=="SIGNALING"||k=="RTC_STATE")say("连接实时音视频");
    else if(k=="GAME_AUTH_OK")say("已连接，等待首帧");
    else if(k=="LOW_MEMORY"||k=="NO_PICTURE"||k.find("FAILED")!=string::npos||k.find("REJECT")!=string::npos||k.find("EXPIRED")!=string::npos||k.find("ERROR")!=string::npos||k.find("REQUIRED")!=string::npos){
        if(k=="LOW_MEMORY")title="内存不足，已停止";
        else if(k=="NO_PICTURE")title="未收到可显示的画面";
        else if(k=="QR_EXPIRED")title="登录码已过期";
        else title="请检查网络、授权或服务状态";
    }
}
void tick(lv_timer_t*){
    if(pid>0){
        static int64_t last=0;
        if(clockms()-last>=1000){report();last=clockms();}
        char b[1536];int n;
        while((n=recv(fd,b,sizeof(b)-1,MSG_DONTWAIT))>0){b[n]=0;process(b);memset(b,0,sizeof b);}
        if(state==EXITING&&clockms()-stopTime>6000)kill(pid,SIGKILL);
        int status=0;
        if(waitpid(pid,&status,WNOHANG)==pid){
            while((n=recv(fd,b,sizeof(b)-1,MSG_DONTWAIT))>0){b[n]=0;process(b);memset(b,0,sizeof b);}
            if(state!=EXITING && WIFSIGNALED(status)){code="WORKER_SIGNAL "+to_string(WTERMSIG(status));health(code.c_str());}
            report();dispose();fill(pixels.begin(),pixels.end(),0);
            if(state==EXITING){
                state=IDLE;
                if(forget){forget=false;bool ok=clearLogin();health(ok?"LOGIN_CLEARED":"CLEAR_FAILED");if(!ok)state=FAILED;}
                say(state==FAILED?"清除失败，请重试":"");
            }
            else{state=FAILED;
                string msg="会话已结束";
                if(code.rfind("QR_EXPIRED",0)==0)msg="登录码已过期";
                if(code.rfind("START_EXPIRED",0)==0)msg="确认超时，请重新登录";
                if(code.rfind("PASSPORT_VERIFICATION_REQUIRED",0)==0||code.rfind("QR_OFFICIAL_RISK_REJECTED",0)==0)msg="请先在官方客户端完成验证";
                if(code.rfind("LOW_MEMORY",0)==0)msg="内存不足，已停止";
                if(code.rfind("NO_PICTURE",0)==0)msg="画面传输中断，已停止";
                if(code.rfind("SAVED_LOGIN_REJECTED",0)==0||code.rfind("SAVED_LOGIN_UNREADABLE",0)==0)msg="授权已失效，请清除后重新扫码";
                if(code.rfind("SAVED_LOGIN_RETRY_LATER",0)==0)msg="恢复失败，请检查网络后重试";
                if(rail&&code.rfind("SDK_DEVICE_FP_",0)==0)msg="官方设备服务未就绪，未排队";
                if(rail&&code.rfind("RAIL_WEB_",0)==0)msg="本次网页授权失败，未排队";
                if(rail&&code.rfind("RAIL_WEB_VERIFICATION_REQUIRED",0)==0)msg="请在官方客户端完成验证，未排队";
                if(rail&&code.rfind("GAME_SDK_SESSION_ENDED",0)==0)msg="云端已结束本次会话";
                say(msg,code.empty()?"连接中断，请检查网络和时间":code);}
        }else if(active&&(state==WAIT||state==PLAY))present();
    }
    if(!active)return;
    int a=cmd;cmd=0;
    if(a==1&&!pid){if(!launch()){state=FAILED;say("客户端启动失败");}}
    if(a==6&&state==AUTHORIZED){hd=!hd;draw();}
    if(a==5&&state==AUTHORIZED){quick=!quick;draw();}
    if(rail&&a==10&&state==AUTHORIZED){webGrant=!webGrant;draw();}
    if(rail&&a==9&&state==AUTHORIZED){
        if(deviceService)unlink(consentPath);
        else{int d=open(consentPath,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(d>=0)close(d);}
        deviceService=access(consentPath,F_OK)==0;draw();
    }
    if(rail&&a==2&&state==AUTHORIZED){
        railNote("START",true);
        if(!emit(fd,deviceService?"I1":"I0")||!emit(fd,webGrant?"W1":"W0"))return;
    }
    if(a==2&&state==AUTHORIZED&&emit(fd,string(quick?"P":"G")+(hd?"1":"0"))){state=WAIT;say(quick?"正在申请快速队列":"正在申请普通队列");}
    if(a==8){
        if(pid){forget=true;stop();}
        else if(clearLogin()){health("LOGIN_CLEARED");stop();}
        else{state=FAILED;say("清除失败，请重试");}
    }
    if(a==3)stop();
    // Leave the waiting worker before a local test. Never request a queue.
    if(a==7&&state==AUTHORIZED){probePending=true;stop();}
    if((a==7||probePending)&&state==IDLE&&!pid){
        probePending=false;
        peak=0;state=PROBE;health("TOUCH_TEST");
        overlay=box(lv_layer_top(),0,0,480,854,0x081a2c,255,0);
        auto line=[](int y,int size,const char*str){
            auto l=lv_label_create(overlay);lv_obj_remove_style_all(l);
            lv_obj_set_style_text_font(l,host->font(size),0);lv_obj_set_width(l,480);
            lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);
            lv_obj_set_style_text_color(l,lv_color_hex(0xe5f6ff),0);
            lv_label_set_text(l,str);lv_obj_set_pos(l,0,y);return l;
        };
        line(63,30,"多点触摸自检");line(130,19,"两指分开，同时按住并滑动");
        indicator=line(378,26,"当前 0     最多 0");
        line(706,19,"系统手势已关闭，音量键可用");
        line(763,22,"短按电源键退出");
        const int colors[]={0x64f4d7,0xf7c15a,0x9a96ff,0xfe7b93,0x84bcff};
        for(int i=0;i<5;i++){
            dots[i]=box(overlay,0,0,64,64,colors[i],160,32);
            box(dots[i],27,27,10,10,0xffffff,255,5);
            lv_obj_add_flag(dots[i],LV_OBJ_FLAG_HIDDEN);
        }
    }
    if(a==4)host->exit_app();
}
}
extern "C" int glass_app_v1(const glass_host*h){host=h;deviceService=rail&&access(consentPath,F_OK)==0;timer=lv_timer_create(tick,4,nullptr);draw();if(remembered())cmd=1;return 0;}
extern "C" int glass_game_v1(){return (state==PLAY||state==PROBE)?2:1;}
extern "C" void glass_contacts_v1(const glass_point *pts,unsigned n){
    if(active&&state==PROBE&&n<=5){
        if(n>peak){peak=n;health(("TOUCH_PEAK "+to_string(n)).c_str());}
        auto msg="当前 "+to_string(n)+"     最多 "+to_string(peak);
        lv_label_set_text(indicator,msg.c_str());
        for(unsigned i=0;i<5;++i){
            if(i>=n)lv_obj_add_flag(dots[i],LV_OBJ_FLAG_HIDDEN);
            else{lv_obj_remove_flag(dots[i],LV_OBJ_FLAG_HIDDEN);lv_obj_set_pos(dots[i],pts[i].x-32,pts[i].y-32);}
        }
        return;
    }
    if(!active||state!=PLAY||!sh||fd<0||n>5||!video.header.w||!video.header.h)return;
    const int w=video.header.w,h=video.header.h;
    Contacts msg;msg.count=n;
    for(unsigned i=0;i<n;++i){
        const int x=clamp(pts[i].y-(854-h)/2,0,h-1);
        const int y=w-1-clamp(pts[i].x-(480-w)/2,0,w-1);
        msg.pt[i]={(uint16_t)pts[i].id,(uint16_t)(x*10000/max(1,h-1)),(uint16_t)(y*10000/max(1,w-1))};
    }
    if(send(fd,&msg,sizeof msg,MSG_NOSIGNAL|MSG_DONTWAIT)!=sizeof msg&&!n)stop();
}
extern "C" int glass_back_v1(){if(state==IDLE)return 0;stop();return 1;}
extern "C" void glass_state_v1(int s){active=s==GLASS_FOREGROUND;if(!active){probePending=false;stop();}}
extern "C" int glass_release_v1(){
    if(pid){stop();return 0;}
    dispose();lv_timer_delete(timer);lv_obj_clean(host->root);return 1;
}
