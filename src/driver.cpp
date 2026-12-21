#include "common.hpp"
#include "dimming.hpp"
#include "glass.h"
extern bool gameInput(const glass_point*,unsigned);
#include <linux/input.h>
#include <cerrno>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
#include <sys/mman.h>
#include <signal.h>
#include <poll.h>
#include <dirent.h>
static int gpu=-1,tf=-1,up=-1,dn=-1,pwr=-1,fifo=-1;
static uint32_t fb,handle,pitch;
static size_t memsz;
static uint8_t *scanout;
static lv_color32_t partial[W*68];
static volatile sig_atomic_t shot,done;
static void signaled(int s){if(s==SIGUSR1)shot=1;else done=1;}
int av::pendingFrame=0;
static void countFrame(){
    if(qa&&av::pendingFrame){
        static int count=0,prev=0;static int64_t t0=0;
        auto t=nowms();
        if(av::pendingFrame<=prev||!count){count=0;t0=t;}
        prev=av::pendingFrame;av::pendingFrame=0;
        if(++count%50==0)fprintf(stderr,"scanout frames=%d submitted=%d span_ms=%lld fps=%.2f\n",count,prev,(long long)(t-t0),1000.*(count-1)/max<int64_t>(1,t-t0));
    }

}
void presentMovie(Bitmap&b){
    int w=b.d.header.w,h=b.d.header.h;
    if(w>W||h>H||!w||!h)return;
    auto p=scanout+(H-h)/2*pitch+(W-w)/2*4;
    if(w*4==int(pitch))memcpy(p,b.pix.data(),w*h*4);
    else for(int i=0;i<h;i++)memcpy(p+i*pitch,b.pix.data()+i*w,w*4);
    countFrame();
}
static bool parked=false;
// Two immutable page positions while tracking. Only the incoming LVGL page
// is updated. No DRM read/modify/write and no object layout on each move.
namespace slide {
vector<uint32_t> incoming,outgoing;
int dir,steps,progress,origin,duration,lastDraw;
int64_t start,previous;
bool ready,tracking,reversing,cache,valid;
int length(){return abs(dir)==1||abs(dir)==4?W:H;}
void rows(int y,const uint32_t*src,int n){
    if(n<=0)return;
    auto dst=scanout+y*pitch;
    if(pitch==W*4)memcpy(dst,src,size_t(n)*W*4);
    else for(int i=0;i<n;i++)memcpy(dst+i*pitch,src+i*W,W*4);
}
void cancel(bool finish){
    if(!dir)return;
    if(finish&&ready)rows(0,incoming.data(),H);
    valid=ready&&cache;
    if(valid)outgoing.swap(incoming);
    else vector<uint32_t>().swap(outgoing);
    dir=0;ready=tracking=reversing=false;
    vector<uint32_t>().swap(incoming);
}
void paint(int d){
    auto a=outgoing.data(),b=incoming.data();
    const int n=length()-d;
    switch(dir){
        case 2: // control centre descends over an anchored background
            rows(0,b+n*W,d);rows(d,a+d*W,n);return;
        case -2: // the same sheet travels back up
            rows(0,a+d*W,n);rows(n,b+n*W,d);return;
        case 3:rows(0,a,n);rows(n,b,d);return;
        case -3:rows(0,b,d);rows(d,a,n);return;
    }
    for(int j=0;j<H;j++,a+=W,b+=W){
        auto p=scanout+j*pitch;
        if(dir>0){
            memcpy(p,a+(dir==1?d:d/4),n*4);
            memcpy(p+4*n,b,d*4);
        }else{
            memcpy(p,b+(dir==-1?n:n/4),d*4);
            memcpy(p+4*d,a,n*4);
        }
    }
}
}
// Retain the last LVGL output on ordinary UI pages. Reading the mapped
// framebuffer takes ~27 ms on this board. Drop this copy before playback.
void cacheSlides(bool enable){
    using namespace slide;
    cache=enable;
    if(dir)return;
    if(!enable){valid=false;vector<uint32_t>().swap(outgoing);return;}
    if(outgoing.empty()){
        outgoing.resize(W*H);valid=false;lv_obj_invalidate(lv_screen_active());
    }
}
bool slideActive(){return slide::dir!=0;}
void beginSlide(int direction,bool manual){
    using namespace slide;
    if(reversing){
        reversing=false;ready=false;lv_obj_invalidate(lv_screen_active());return;
    }
    cancel(true);
    if(!direction||parked)return;
    auto t=nowms();
    incoming.resize(W*H);outgoing.resize(W*H);
    if(!valid){
        if(pitch==W*4)memcpy(outgoing.data(),scanout,W*H*4);
        else for(int j=0;j<H;j++)memcpy(outgoing.data()+W*j,scanout+j*pitch,W*4);
    }
    valid=false;
    dir=direction;ready=false;tracking=manual;steps=progress=origin=0;
    duration=235;lastDraw=-1;
    if(qa)fprintf(stderr,"transition dir=%d manual=%d capture=%lld\n",dir,manual,(long long)(nowms()-t));
    lv_obj_invalidate(lv_screen_active());
}
void trackSlide(int d){
    if(slide::tracking)slide::progress=clamp(d,0,slide::length());
}
void releaseSlide(bool commit){
    using namespace slide;
    if(!dir||!tracking)return;
    if(qa)fprintf(stderr,"release dir=%d displacement=%d commit=%d\n",dir,progress,commit);
    if(!commit){
        progress=length()-progress;dir=-dir;
        outgoing.swap(incoming);reversing=true;
    }
    tracking=false;start=nowms();previous=0;origin=progress;
    duration=105+(length()-origin)*135/length();steps=0;
}
void slideTick(){
    using namespace slide;
    if(!dir||!ready)return;
    int64_t t=nowms();
    if(tracking){
        if(progress==lastDraw||t-previous<11)return;
    }else{
        if(t-previous<13)return;
        float rem=max(0.f,1.f-float(t-start+5)/duration);
        progress=length()-int((length()-origin)*rem*rem*rem);
    }
    previous=t;steps++;
    paint(progress);lastDraw=progress;
    if(!tracking&&progress==length()){
        if(qa)fprintf(stderr,"settled dir=%d steps=%d ms=%lld\n",dir,steps,(long long)(nowms()-start));
        cancel(false);
    }
}

static void flush(lv_display_t*d,const lv_area_t*a,uint8_t*p){
    int len=(a->x2-a->x1+1)*4;
    if(slide::dir){
        for(int y=a->y1;y<=a->y2;y++,p+=len)memcpy(slide::incoming.data()+y*W+a->x1,p,len);
        if(!slide::ready&&lv_display_flush_is_last(d)){
            slide::start=nowms();slide::previous=0;slide::ready=true;
        }
        lv_display_flush_ready(d);return;
    }
    bool mirror=slide::cache&&!slide::outgoing.empty();
    for(int y=a->y1;y<=a->y2;y++,p+=len){
        if(mirror)memcpy(slide::outgoing.data()+W*y+a->x1,p,len);
        memcpy(scanout+y*pitch+4*a->x1,p,len);
    }
    if(lv_display_flush_is_last(d)){slide::valid=mirror;countFrame();}
    lv_display_flush_ready(d);
}
static int px=0,py=0;static bool contact=false;
static void pointer(lv_indev_t*,lv_indev_data_t*d){
    d->point.x=px;d->point.y=py;d->state=contact?LV_INDEV_STATE_PRESSED:LV_INDEV_STATE_RELEASED;
}
static lv_indev_t* indev;
extern void powerKey(bool down);
extern void cancelPowerKey();
extern bool blockInput(int,int);
extern bool testPoint(int,int,bool);
extern bool testFrame(const glass_point*,unsigned);
static void sendpoint(int x,int y,bool down){

    static bool intercept=false;
    if(!contact&&down)slide::cancel(true);
    if(!contact&&down)intercept=blockInput(x,y);
    px=clamp(x,0,W-1);py=clamp(y,0,H-1);contact=down;
    if(!intercept){lv_indev_read(indev);if(!down)lv_indev_reset(indev,nullptr);}
    touch(px,py,down);
}

static uint32_t cid,crtc;
namespace dimming {
static int applied=-1;
int currentWhite(){
    uint16_t red[256],green[256],blue[256];
    if(drmModeCrtcGetGamma(gpu,crtc,256,red,green,blue))return 255;
    return applied=red[255]/257;
}
void setWhite(int peak){
    if(peak==applied)return;
    uint16_t table[256];
    for(int i=0;i<256;i++)table[i]=((i*peak+127)/255)*257;
    if(drmModeCrtcSetGamma(gpu,crtc,256,table,table,table)){
        perror("DRM backlight LUT");
        return;
    }
    applied=peak;
}
}
static drmModeModeInfo m{};
static string inhibit;
static int64_t retryTouch=0;
static void touchPower(bool stop){
    if(inhibit.empty())return;
    write1(inhibit,stop?"1":"0");
    if(read1(inhibit)!=(stop?"1":"0")){
        fprintf(stderr,"touch inhibit %d failed\n",stop);
        if(!stop)retryTouch=nowms()+1200;
    }else retryTouch=0;
}
void displayPower(bool off,bool panelOnly){
    slide::cancel(false);slide::valid=false;
    auto timer=lv_display_get_refr_timer(lv_display_get_default());
    if(off){
        lv_timer_pause(timer);
        if(!panelOnly)touchPower(true);
        lv_indev_reset(indev,nullptr);
        contact=false;
        if(!drmModeSetCrtc(gpu,crtc,0,0,0,nullptr,0,nullptr))parked=true;
        else perror("DRM blank");
    }else{
        if(parked){
            if(drmModeSetCrtc(gpu,crtc,fb,0,0,&cid,1,&m)){
                perror("DRM restore");
                if(drmModeSetCrtc(gpu,crtc,fb,0,0,&cid,1,&m))quit=true;
            }
            parked=false;
        }
        if(!panelOnly)touchPower(false);
        lv_timer_resume(timer);
    }
}
void waitKeys(int timeout){
    pollfd fds[]={{pwr,POLLIN,0},{up,POLLIN,0},{dn,POLLIN,0},{fifo,POLLIN,0}};
    poll(fds,4,(pwr<0||up<0||dn<0)?min(100,timeout):timeout);
}

static void openkeys(){
    for(int n=0;n<10;n++){
        string name=read1("/sys/class/input/event"+to_string(n)+"/device/name");
        int *fd=name=="dx touch screen"?&tf:name=="recover-volume-up"?&up:name=="loder-volume-down"?&dn:name=="g2-power-key"?&pwr:nullptr;
        if(fd&&*fd<0){
            *fd=open(("/dev/input/event"+to_string(n)).c_str(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
            if(fd==&tf&&tf>=0){
                inhibit="/sys/class/input/event"+to_string(n)+"/device/inhibited";
                touchPower(parked);
            }
        }
    }
}
bool displayInit(){
    signal(SIGINT,signaled);signal(SIGTERM,signaled);signal(SIGUSR1,signaled);signal(SIGPIPE,SIG_IGN);
    gpu=open("/dev/dri/card0",O_RDWR|O_CLOEXEC);
    if(gpu<0)return false;
    drmModeRes *res=drmModeGetResources(gpu);if(!res)return false;

    for(int i=0;i<res->count_connectors&&!cid;i++){
        auto*c=drmModeGetConnector(gpu,res->connectors[i]);if(!c)continue;
        if(c->connection==DRM_MODE_CONNECTED)for(int j=0;j<c->count_modes;j++)if(c->modes[j].hdisplay==W&&c->modes[j].vdisplay==H){
            cid=c->connector_id;m=c->modes[j];break;
        }
        drmModeFreeConnector(c);
    }
    if(res->count_crtcs)crtc=res->crtcs[0];
    drmModeFreeResources(res);if(!cid||!crtc)return false;
    drm_mode_create_dumb b{};b.width=W;b.height=H;b.bpp=32;
    if(drmIoctl(gpu,DRM_IOCTL_MODE_CREATE_DUMB,&b))return false;
    handle=b.handle;pitch=b.pitch;memsz=b.size;
    uint32_t h[4]={handle},p[4]={pitch},o[4]={};
    if(drmModeAddFB2(gpu,W,H,DRM_FORMAT_XRGB8888,h,p,o,&fb,0))return false;
    drm_mode_map_dumb map{};map.handle=handle;
    if(drmIoctl(gpu,DRM_IOCTL_MODE_MAP_DUMB,&map))return false;
    scanout=(uint8_t*)mmap(nullptr,b.size,PROT_READ|PROT_WRITE,MAP_SHARED,gpu,map.offset);
    if(scanout==MAP_FAILED||drmModeSetCrtc(gpu,crtc,fb,0,0,&cid,1,&m))return false;
    lv_init();lv_tick_set_cb([]()->uint32_t{return (uint32_t)nowms();});
    auto*d=lv_display_create(W,H);
    lv_display_set_color_format(d,LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_buffers(d,partial,nullptr,sizeof partial,LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d,flush);
    lv_timer_set_period(lv_display_get_refr_timer(d),16);
    indev=lv_indev_create();lv_indev_set_type(indev,LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev,pointer);lv_indev_set_mode(indev,LV_INDEV_MODE_EVENT);
    openkeys();
    if(qa){unlink("/run/glass.input");mkfifo("/run/glass.input",0600);fifo=open("/run/glass.input",O_RDWR|O_NONBLOCK|O_CLOEXEC);}
    fprintf(stderr,"DRM %dx%d pitch=%u, input=%d,%d,%d,power=%d\n",W,H,pitch,tf,up,dn,pwr);
    return true;
}
// D300T9307V1 / CST128A, board-specific, measured in portrait space.
// Keep both endpoints reachable. Limit the edge gain to 4x (X) and 3x (Y).
static int panelAxis(int v,bool vertical){
    static constexpr int rawX[]={0,17,41,147,254,330,432,472,479};
    static constexpr int rawY[]={0,51,106,275,452,595,760,839,853};
    static constexpr int lcdX[]={0,36,60,150,240,328,417,451,479};
    static constexpr int lcdY[]={0,43,91,259,427,587,751,811,853};
    const auto raw=vertical?rawY:rawX,lcd=vertical?lcdY:lcdX;
    constexpr int last=sizeof(rawX)/sizeof(*rawX)-1;
    static_assert(sizeof(rawY)==sizeof(rawX)&&sizeof(lcdX)==sizeof(rawX)&&sizeof(lcdY)==sizeof(rawY));
    v=clamp(v,0,raw[last]);int i=1;
    while(i<last&&v>raw[i])++i;
    int d=raw[i]-raw[i-1];
    return lcd[i-1]+((v-raw[i-1])*(lcd[i]-lcd[i-1])+d/2)/d;
}
void inputs(){
    if(done){quit=true;return;}
    if(!parked&&retryTouch&&nowms()>=retryTouch)touchPower(false);
    static int x=0,y=0,slot=0,primary=-1;
    static bool changed=false,awaitLift=false;
    struct ContactSlot {int id=-1,x=0,y=0;};
    static ContactSlot fingers[5];
    static bool suppressed=false,dropped=false;
    static int64_t retry=0;
    if((tf<0||up<0||dn<0||pwr<0)&&nowms()>retry){openkeys();retry=nowms()+1000;}
    for(int *slotFd:{&tf,&up,&dn,&pwr}){
        int fd=*slotFd;
        if(fd<0)continue;
        input_event events[32];ssize_t n;
        while((n=read(fd,events,sizeof events))>0)for(int i=0;i<int(n/sizeof(input_event));i++){
            auto&e=events[i];
            if(fd==pwr){if(e.type==EV_KEY&&e.code==KEY_POWER&&e.value!=2)powerKey(e.value);continue;}
            if(fd!=tf){
                if(e.type==EV_KEY&&e.value==1){
                    int v=av::master();if(v>=0)setvol(v+(e.code==KEY_VOLUMEUP?5:-5));
                    hud();
                }
                continue;
            }
            if(e.type==EV_SYN&&e.code==SYN_DROPPED){
                dropped=true;for(auto&v:fingers)v.id=-1;
                gameInput(nullptr,0);primary=-1;awaitLift=true;changed=false;
                if(contact){contact=false;lv_indev_reset(indev,nullptr);}
            }
            if(dropped){
                if(e.type!=EV_SYN||e.code!=SYN_REPORT)continue;
                dropped=false;
                input_absinfo a{};
                if(ioctl(fd,EVIOCGABS(ABS_MT_SLOT),&a)==0)slot=a.value;
                int ids[6]={ABS_MT_TRACKING_ID},xs[6]={ABS_MT_POSITION_X},ys[6]={ABS_MT_POSITION_Y};
                if(!ioctl(fd,EVIOCGMTSLOTS(sizeof ids),ids)&&!ioctl(fd,EVIOCGMTSLOTS(sizeof xs),xs)
                    &&!ioctl(fd,EVIOCGMTSLOTS(sizeof ys),ys))
                    for(int j=0;j<5;++j)fingers[j]={ids[j+1],xs[j+1],ys[j+1]};
                changed=true;
            }
            if(e.type==EV_ABS&&e.code==ABS_MT_SLOT)slot=e.value;
            if(e.type==EV_ABS&&slot>=0&&slot<5){
                auto&v=fingers[slot];
                if(e.code==ABS_MT_POSITION_X)v.x=e.value;
                if(e.code==ABS_MT_POSITION_Y)v.y=e.value;
                if(e.code==ABS_MT_TRACKING_ID)v.id=e.value;
                changed=true;
            }
            if(e.type==EV_KEY&&e.code==BTN_TOUCH&&!e.value){
                for(auto&v:fingers)v.id=-1;
                changed=true;
            }
            if(e.type==EV_SYN&&e.code==SYN_REPORT&&changed){
                glass_point pts[5];unsigned count=0;
                for(auto&v:fingers)if(v.id>=0)pts[count++]={v.id,panelAxis(v.x,false),panelAxis(v.y,true)};
                if(testFrame(pts,count)){changed=false;continue;}
                // Track one identity for LVGL. Never jump to the remaining finger mid-drag.
                if(!count)awaitLift=false;
                if(primary<0&&count&&!awaitLift)primary=pts[0].id;
                bool pen=false;
                for(auto&v:fingers)if(v.id>=0&&v.id==primary){x=v.x;y=v.y;pen=true;break;}
                if(!pen){primary=-1;awaitLift=count!=0;}
                if(testPoint(x,y,pen)){changed=false;continue;}
                if(gameInput(pts,count)){
                    if(contact){contact=false;lv_indev_reset(indev,nullptr);}
                    suppressed=count>0;
                }else if(suppressed){if(!count)suppressed=false;}
                else if(pen||contact)sendpoint(panelAxis(x,false),panelAxis(y,true),pen);
                changed=false;
            }
        }
        // The ADC may change owner while an app is running. A disconnected
        // key must not synthesize a click or leave a long press armed.
        if(slotFd!=&tf && (n==0 || (n<0 && errno==ENODEV))){
            if(slotFd==&pwr)cancelPowerKey();
            close(fd);
            *slotFd=-1;
            retry=0;
        }
    }
    if(fifo>=0){
        static string q;char buf[256];int n=read(fifo,buf,sizeof buf);
        if(n>0)q.append(buf,n);
        while(q.find('\n')!=string::npos){
            string line=q.substr(0,q.find('\n'));q.erase(0,line.size()+1);int a,b,c;
            if(line=="short-power"){powerKey(true);powerKey(false);}
            else if(sscanf(line.c_str(),"%d %d %d",&a,&b,&c)==3)sendpoint(a,b,c);
        }
    }
}
void capture(){
    if(!shot)return;
    shot=0;
    FILE*f=fopen("/tmp/glass.bgra.tmp","wb");if(!f)return;
    for(int i=0;i<H;++i)fwrite(scanout+pitch*i,1,W*4,f);
    fclose(f);rename("/tmp/glass.bgra.tmp","/tmp/glass.bgra");
}
void displayClose(){
    if(fifo>=0)unlink("/run/glass.input");
    if(scanout&&scanout!=MAP_FAILED)munmap(scanout,memsz);
    if(fb)drmModeRmFB(gpu,fb);
    if(handle){drm_mode_destroy_dumb dd{};dd.handle=handle;drmIoctl(gpu,DRM_IOCTL_MODE_DESTROY_DUMB,&dd);}
    if(gpu>=0)close(gpu);
}
