namespace browser {extern pid_t worker;}
namespace packages {extern pid_t worker;}
namespace cable {extern pid_t worker;}
#include "standby.inc"
namespace energy {
const string cpu="/sys/devices/system/cpu/",policy=cpu+"cpufreq/policy0/";
constexpr auto marker="/run/glass-cpu-down";
int64_t probeAt=0,nextSample=0,nextLive=0,idleSince=0,retryAt=0,holdUntil=0;
int low=0,high=0,load=-1,peak=-1,online=3,thermal=0,quiet=0;
bool limited=false,sleepBoost=false;
int requestedLimit=0,requestedMin=0,sleepBase=589824;
int64_t holdFloorUntil=0;
int number(string file,int fallback=-1){
    string s=read1(file);int v;
    return sscanf(s.c_str(),"%d",&v)==1?v:fallback;
}
struct Counters{unsigned long long total=0,idle=0;};
Counters prevCPU[3];
void sampleCPU(){
    FILE*f=fopen("/proc/stat","r");
    load=peak=-1;
    if(!f)return;
    char buf[384];int n=0,sum=0;
    while(fgets(buf,sizeof buf,f)){
        if(strncmp(buf,"cpu",3))break;
        if(buf[3]==' ')continue;
        unsigned long long u,nice,s,id,w,irq,soft,st;int i;
        if(sscanf(buf,"cpu%d %llu %llu %llu %llu %llu %llu %llu %llu",&i,&u,&nice,&s,&id,&w,&irq,&soft,&st)!=9||i<0||i>2)continue;
        auto total=u+nice+s+id+w+irq+soft+st,idle=id+w;
        auto &p=prevCPU[i];
        if(p.total&&total>p.total&&idle>=p.idle){
            auto dt=total-p.total;
            int busy=clamp(int((dt-min(dt,idle-p.idle))*100/dt),0,100);
            peak=max(peak,busy);sum+=busy;n++;
        }
        p={total,idle};
    }
    fclose(f);
    if(n==online)load=sum/n;else peak=-1;
}
void cap(bool slow){
    if(read1(policy+"scaling_driver")!="g2-shared"||read1(policy+"scaling_governor")!="ondemand")return;
    int floor=number(policy+"cpuinfo_min_freq"),top=number(policy+"cpuinfo_max_freq");
    if(floor<=0||top<floor)return;
    int base=clamp(slow?sleepBase:589824,floor,top);
    if(thermal==2)base=floor;
    int limit=slow||thermal==2?base:thermal==1?min(top,1008000):top;
    int curMin=number(policy+"scaling_min_freq"),curMax=number(policy+"scaling_max_freq");
    // Expand first. A minimum above the old ceiling can otherwise be
    // clamped while the cpufreq QoS work item is still running.
    if(curMax<limit)write1(policy+"scaling_max_freq",to_string(limit));
    if(curMin!=base)write1(policy+"scaling_min_freq",to_string(base));
    if(curMax>limit)write1(policy+"scaling_max_freq",to_string(limit));
    if(curMin!=base||curMax!=limit)nextSample=0;
    // Frequency QoS may apply a new ceiling from a workqueue. Do not
    // mistake the previous sysfs value for the new request.
    requestedLimit=limit;requestedMin=base;
    limited=limit<top;
}
void cores(int want){
    if(want==online)return;
    if(want<online){
        if(nowms()<retryAt||exists("/userdata/.glass-keep-cores"))return;
        write1(marker,"1");if(!exists(marker))return;
    }
    for(int i=online-1;i>=want;--i)write1(cpu+"cpu"+to_string(i)+"/online","0");
    for(int i=online;i<want;++i)write1(cpu+"cpu"+to_string(i)+"/online","1");
    if(read1(cpu+"online")!=(want==3?"0-2":want==2?"0-1":"0")){
        for(int i=1;i<=2;i++)write1(cpu+"cpu"+to_string(i)+"/online","1");
        want=read1(cpu+"online")=="0-2"?3:1;
        retryAt=nowms()+60000;
    }
    online=want;
    if(online==3)unlink(marker);
    for(auto &p:prevCPU)p={};
    low=high=0;load=peak=-1;nextSample=0;
    if(qa)fprintf(stderr,"cpu online=%d\n",online);
}
void restore(){
    if(online==3&&exists(marker))online=1;
    cap(false);cores(3);idleSince=nowms();
}
void input(){
    if(asleep)return;
    idleSince=nowms();low=0;
    if(limited&&!thermal)cap(false);
    if(online<3)cores(3);
}
void screen(bool off){
    sleepBoost=false;sleepBase=589824;holdFloorUntil=nowms()+4500;
    if(!off)restore();else cap(true);
    holdUntil=0;
    probeAt=nextSample=nextLive=0;low=high=quiet=0;load=peak=-1;
    for(auto &p:prevCPU)p={};
}
int awakeMinimum(int64_t now){
    if(now-idleSince<10000||runtime::gameMode()||av::busy||
       (playingMovie&&av::active&&!av::paused))return 3;
    if(now-idleSince<32000||av::recording||(av::active&&!av::paused)||
       shop::job>0||browser::worker>0||packages::worker>0||cable::worker>0)return 2;
    for(auto&c:runtime::slots)if(c&&!c->closing&&c->started&&c->last==GLASS_BACKGROUND)return 2;
    auto m=read1("/run/glass-usb.mode");
    return m=="dual"||m=="mtp"?2:1;
}
const string keyScan="/sys/bus/platform/devices/ff4e8000.adc/scan";
// Piggyback on the existing load checks. No new timer/thread. The helper
// rechecks the fault under a lock before returning SARADC to the BSP.
static void keyHealth(int64_t now){
    static int64_t next=0;
    static int last=-1,bad=0;
    static pid_t helper=0;
    if(now<next)return;
    next=now+1000;
    if(helper>0){
        int rc=0;
        if(waitpid(helper,&rc,WNOHANG)==0)return;
        fprintf(stderr,"key recovery status=%d\n",rc);
        helper=0;
    }
    if(!exists(keyScan)){bad=0;last=-1;return;}
    int ticks=-1;
    bool good=sscanf(read1("/sys/module/g2_m0/parameters/status").c_str(),"alive=1 ticks=%d",&ticks)==1 &&
        last!=ticks && read1(keyScan).find("valid=1 ")==0;
    last=ticks;
    if(good){bad=0;return;}
    if(++bad<2)return;
    bad=0;
    helper=fork();
    if(!helper){
        execl("/usr/bin/g2-m0-keys","g2-m0-keys","recover",(char*)nullptr);
        _exit(127);
    }
    next=now+3000;
}
void balance(int64_t now){
    if(now<probeAt)return;
    bool rested=asleep&&online==1&&!sleepBoost&&peak>=0&&peak<20&&
        !standby::background&&wireless<=0&&now-standby::sleepAt>5000;
    probeAt=now+(!asleep?300:rested?1000:standby::background?300:500);
    keyHealth(now);
    sampleCPU();
    int temp=number("/sys/class/thermal/thermal_zone0/temp");
    int level=temp>=100000||(thermal==2&&temp>=95000)?2:
              temp>=85000||(thermal&&temp>=80000)?1:0;
    bool changed=level!=thermal;
    thermal=level;
    if(exists("/run/g2-low")){if(online<3||limited)restore();return;}
    bool retry=requestedLimit&&(number(policy+"scaling_max_freq")!=requestedLimit||
                               number(policy+"scaling_min_freq")!=requestedMin);
    if(asleep){
        // Only a busy CPU can open the frequency ceiling. Require consecutive
        // quiet windows before closing it to avoid toggling on every burst.
        bool before=sleepBoost;
        if(peak>70){quiet=0;sleepBoost=true;}
        else if(peak>=0&&++quiet>=2){quiet=2;sleepBoost=false;}
        // Keep the existing floor for media and core transitions. Enter
        // the lowest tier only after radio activity and CPU load settle.
        int previous=sleepBase;
        if(peak>45||standby::background||wireless>0||online>1)holdFloorUntil=now+3500;
        sleepBase=589824;
        if(now>=holdFloorUntil&&!sleepBoost&&online==1){
            bool offline=standby::owned||!::online();
            sleepBase=offline&&now-wifi::lastTraffic>5000?196608:393216;
            // Volatile minimum for matched-frequency measurements.
            int test=number("/run/glass-idle-min");
            if(test==393216||test==589824)sleepBase=max(test,sleepBase);
        }
        if(changed||retry||before!=sleepBoost||previous!=sleepBase)cap(!sleepBoost);
    }else if(changed||retry||(limited&&!thermal))cap(false);
    if(qa)fprintf(stderr,"policy t=%lld sleep=%d n=%d avg=%d peak=%d request=%d retry=%d\n",
        (long long)now,asleep,online,load,peak,requestedLimit,retry);
    if(exists("/userdata/.glass-keep-cores")){if(!asleep)input();else cores(3);return;}
    int floor=asleep?1:awakeMinimum(now);
    if(online<floor){cores(floor);return;}
    if(load<0)return;
    // One saturated thread needs a faster clock, not a third core.
    // Use the mean for hotplug and the busiest CPU for the sleep frequency cap.
    high=load>(asleep?70:50)?min(3,high+1):0;
    if(online<3&&high>=2){
        cores(online+1);holdUntil=now+(asleep?3500:7000);return;
    }
    // Leave room for bursts on the remaining cores. Change only one at a time.
    low=load*online<(online-1)*(asleep?54:35)?min(10,low+1):0;
    if(online>floor&&now>=holdUntil&&low>=(asleep?3:6))cores(online-1);
}
struct Activity {string front,background;int count=0;};
struct Sample {
    int64_t t;
    int full=0,reserve=0;
    int uv=0,ua=0,percent=-1,mhz=0,cores=0,busy=-1;
    int khz=0,osc=0,capKhz=-1,peakLoad=-1,temp=-1,mask=1;
    bool sleep=false,ok=false,viaM0=false;
    bool keyM0=false;
    int warning=-1;
    const char *radio="unknown";
    const char *schedule="awake";
    shared_ptr<Activity> apps;
    int mw()const{return int(lround(double(uv)*ua/1e9));}
};
deque<Sample> history;
Sample readSample(int64_t now){
    Sample a{};a.t=now;a.sleep=asleep;a.busy=load;
    a.keyM0=exists(keyScan);
    a.radio=standby::state();
    if(asleep)a.schedule=sleepBoost?"boost":standby::background?"background":"idle";
    // Only the screen-off logger may wait for an M0 tick. Keep UI reads
    // and the independent shutdown monitor on the original Linux driver.
    if(asleep){
        static int64_t retry=0;
        if(now>=retry){
            string pair=read1("/sys/module/g2_m0/parameters/battery");
            a.viaM0=sscanf(pair.c_str(),"%d %d",&a.uv,&a.ua)==2&&
                a.uv>=1800000&&a.uv<=5500000&&a.ua>-5000000&&a.ua<5000000;
            if(!a.viaM0)retry=now+30000;
            else sscanf(read1("/sys/module/g2_m0/parameters/low_voltage").c_str(),
                        "selftest=1 ticket=%*u level=%d",&a.warning);
        }
    }
    if(!a.viaM0){
        a.uv=number(BAT+"voltage_now");
        a.ua=number(BAT+"current_now",INT_MIN);
    }
    auto pack=battery::sample();
    a.percent=pack.percent;a.full=pack.full;a.reserve=pack.reserve;
    a.ok=a.uv>0&&a.uv<=5500000&&a.ua>-5000000&&a.ua<5000000;
    if(sscanf(read1("/sys/module/g2_cpufreq/parameters/clock_sample").c_str(),"%d %d",&a.khz,&a.osc)!=2)
        a.khz=number(policy+"scaling_cur_freq",0);
    if(!a.khz)a.khz=number("/sys/kernel/debug/clk/armclk/clk_rate",0)/1000;
    a.mhz=(a.khz+500)/1000;
    a.capKhz=number(policy+"scaling_max_freq",0);
    a.temp=number("/sys/class/thermal/thermal_zone0/temp");
    a.peakLoad=peak;
    for(int i=1;i<=2;i++)if(read1(cpu+"cpu"+to_string(i)+"/online")=="1")a.mask|=1<<i;
    a.cores=__builtin_popcount(a.mask);
    return a;
}
shared_ptr<Activity> activity(){
    Activity a;
    string active;
    int p=page;
    if(p==INPUT)p=ime::callback?ime::origin:NET;
    if(p==INBOX)p=PANEL;
    auto add=[&](string id,string name){
        if(id==active)return;
        if(!a.background.empty())a.background+=" · ";
        a.background+=name;a.count++;
    };
    if(asleep)a.front="息屏";
    else if(guard::sheet)a.front="锁屏";
    else if(p==APP||(p==PLAY&&remote)){active=leaf(appdir);a.front=appname;}
    else if(p==LIB||p==VIEW||p==PLAY){int k=p==VIEW?PHOTO:p==PLAY?(playingMovie?VIDEO:MUSIC):kind;active="@"+to_string(k);a.front=titles[k];}
    else if(p==TIMER||p==CALC||p==RECORD){active="@"+to_string(p);a.front=titles[p];}
    else if(p==STORE||p==PACKAGE){active="@8";a.front="应用商店";}
    else if(p==BROWSE||p==FILEOPS){active="@4";a.front="文件管理";}
    else a.front=p==HOME?"桌面":p==TASKS?"多任务":p==PANEL?"控制中心":p==NET||p==CONFIRM_NET?"无线网络":"设置";
    a.count=!active.empty();
    if(alarmAt)add("@6","计时器");
    if(av::recording)add("@2",titles[RECORD]);
    else if(av::active&&!av::paused&&!runtime::audible()&&!playingMovie)add("@3",titles[MUSIC]);
    if(shop::job>0&&p!=STORE)add("@8","应用商店");
    for(auto&c:runtime::slots)if(c&&!c->closing&&c->started&&
        (c->last==GLASS_BACKGROUND||c->last==GLASS_SCREEN_OFF||runtime::owns(c->id)))
        add(c->id,appTitle(c->id));
    if(!history.empty()){
        auto h=history.back().apps;
        if(h->front==a.front&&h->background==a.background&&h->count==a.count)return h;
    }
    return make_shared<Activity>(move(a));
}
string fmt(double v,int places=1){char s[48];snprintf(s,sizeof s,"%.*f",places,v);return s;}
string state(const Sample&a){
    return !a.ok?"未读到电流":a.full&&a.ua> -20000?"已充满":a.ua>=20000?"充电中":a.ua<=-20000?"放电中":"微电流";
}
string pct(const Sample&a){return a.percent<0?"—":to_string(a.percent)+"%";}
string processor(const Sample&a){
    return to_string(a.cores)+" 核  "+(a.mhz?"档位 "+to_string(a.mhz)+" MHz":"频率未知")+
           (a.busy<0?"":"   负载 "+to_string(a.busy)+"%");
}
Obj gauge,volts,flow,watts,processorText;
void live(const Sample&a){
    change(gauge,pct(a));change(volts,state(a)+(a.ok?"   "+fmt(a.uv/1e6,3)+" V":""));
    change(flow,a.ok?fmt(a.ua/1000.)+" mA":"—");
    change(watts,a.ok?to_string(a.mw())+" mW":"—");
    change(processorText,processor(a));
}
void summary(){
    style::card(20,137,440,235,32);
    gauge=label(42,144,151,62,"",37,WHITE,0);
    volts=label(178,150,255,52,"",20,0x87ebc5,2);
    flow=label(42,205,190,44,"",23,WHITE,0);
    watts=label(234,205,198,44,"",23,WHITE,2);
    label(42,250,396,32,"电池端净值    + 充电    − 放电",17,SOFT,0);
    block(41,294,394,1,0,WHITE,33);
    processorText=label(42,305,292,52,"",17,WHITE,0);
    label(335,305,99,52,"看曲线 ›",19,0x8bcaff);
    action(20,137,440,235,[]{openPage(POWER_LOG);});
    live(readSample(nowms()));
}
string clockAt(int64_t t,bool day=false){
    auto now=time(nullptr);
    if(now<1700000000)return "+"+stamp(int(t/1000));
    time_t when=now-(nowms()-t)/1000;
    char b[40];strftime(b,sizeof b,day?"%m-%d %H:%M:%S":"%H:%M:%S",localtime(&when));return b;
}
constexpr int pxWide=396,pxTall=76;
constexpr int windows[]={600,3600,86400};
int period=0;int64_t left=0,right=0,pin=-1;
bool totals=false;
Obj graphs[3],keys[3],values[3],cursor[3],started,ended,clockLabel,focus,bg,cpuLine;
Bitmap planes[3];
int atX(int64_t t){return clamp(int((t-left)*(pxWide-1)/max<int64_t>(1,right-left)),0,pxWide-1);}
void summaryStats(){
    double mahIn=0,mahOut=0,whIn=0,whOut=0,out[2]={},secs[2]={};
    for(size_t j=1;j<history.size();j++){
        auto&a=history[j-1];auto&b=history[j];
        if(a.t<left||!a.ok||!b.ok||b.t-a.t>12500||a.sleep!=b.sleep)continue;
        double seconds=(b.t-a.t)/1000.;
        double p=(double(a.uv)*a.ua+double(b.uv)*b.ua)/2e9;
        double mah=seconds*(double(a.ua)+b.ua)/7200000.;
        if(a.ua>=20000&&b.ua>=20000){whIn+=seconds*p/3600;mahIn+=mah;}
        else if(a.ua<=-20000&&b.ua<=-20000){
            mahOut-=mah;whOut-=seconds*p/3600;secs[a.sleep]+=seconds;out[a.sleep]-=seconds*p;
        }
    }
    auto avg=[&](int i){
        return secs[i]>0?fmt(out[i]/secs[i],0)+" mW   ·   "+to_string(int(secs[i]))+" 秒":"暂无连续放电样本";
    };
    change(clockLabel,"时段估算   充入 "+fmt(whIn,2)+"   放出 "+fmt(whOut,2)+" mWh");
    change(focus,"亮屏   "+avg(0));change(bg,"息屏   "+avg(1));
    change(cpuLine,"连续区间   充入 "+fmt(mahIn)+"   放出 "+fmt(mahOut)+" mAh");
}
void details(){
    if(history.empty())return;
    auto it=lower_bound(history.begin(),history.end(),pin,[](const Sample&a,int64_t t){return a.t<t;});
    if(pin<0||it==history.end())it=prev(history.end());
    else if(it!=history.begin()&&pin-prev(it)->t<it->t-pin)--it;
    auto&a=*it;
    int x=atX(a.t);
    for(auto c:cursor)lv_obj_set_x(c,42+x);
    change(values[0],a.ok?fmt(a.ua/1000.)+" mA  /  "+to_string(a.mw())+" mW":"暂无读数");
    change(values[1],pct(a)+(a.ok?"    "+fmt(a.uv/1e6,3)+" V":""));
    change(values[2],to_string(a.apps->count)+" 个   ·   "+(a.sleep?"息屏":"亮屏"));
    change(clockLabel,clockAt(a.t,true)+"    "+state(a)+(string(a.radio)=="parked"?"    无线休眠":""));
    change(focus,"前台   "+a.apps->front);
    change(bg,"后台   "+(a.apps->background.empty()?"无":a.apps->background));
    change(cpuLine,processor(a));
    if(totals)summaryStats();
}
void paint(){
    if(history.empty())return;
    right=history.back().t;
    left=max<int64_t>(history.front().t,right-1000LL*windows[period]);
    if(pin>=0&&pin<left)pin=left;
    auto start=lower_bound(history.begin(),history.end(),left,[](const Sample&a,int64_t t){return a.t<t;});
    int peak=20,bottom=100,top=0,apps=2;
    for(auto i=start;i!=history.end();++i){
        if(i->ok)peak=max(peak,abs(i->mw()));
        if(i->percent>=0){bottom=min(bottom,i->percent);top=max(top,i->percent);}
        apps=max(apps,i->apps->count);
    }
    bottom=clamp(min(bottom,top-5),0,95);top=clamp(max(top,bottom+5),5,100);
    change(keys[0],"净功率   ±"+to_string(peak));
    change(keys[1],"电量   "+to_string(bottom)+"–"+to_string(top)+"%");
    change(keys[2],"运行应用   0–"+to_string(apps));
    change(started,clockAt(left));change(ended,clockAt(right));
    for(int k=0;k<3;k++){
        auto &v=planes[k].pix;
        fill(v.begin(),v.end(),0xff152743u);
        for(auto i=start;i!=history.end()&&next(i)!=history.end();++i){
            if(!i->sleep)continue;
            int x=atX(i->t),end=atX(next(i)->t);
            for(int y=0;y<pxTall;y++)
                fill(v.begin()+y*pxWide+x,v.begin()+y*pxWide+end,0xff283e5bu);
        }
        auto pixel=[&](int x,int y,uint32_t color){
            if(x>=0&&x<pxWide&&y>=0&&y<pxTall)v[y*pxWide+x]=color|0xff000000;
        };
        for(int x=0;x<pxWide;x++){
            for(int y=0;y<pxTall;y+=2)if(x%66==0)pixel(x,y,0x324763);
            pixel(x,pxTall/2,k?0x243a56:0x597694);
        }
        int x0=-1,y0=0;int64_t t0=0;
        for(auto i=start;i!=history.end();++i){
            auto&a=*i;
            if((k==0&&!a.ok)||(k==1&&a.percent<0)){x0=-1;continue;}
            int x=atX(a.t),y=k==0?38-a.mw()*34/peak:k==1?72-(a.percent-bottom)*68/(top-bottom):72-a.apps->count*68/apps;
            unsigned col=k==0?(a.mw()>=0?0x76edbf:0xffb26a):k==1?0x73c0ff:0xc4aeff;
            if(x0<0||a.t-t0>12500){x0=x;y0=y;}
            int d=max(1,max(x-x0,abs(y-y0)));
            for(int j=0;j<=d;j++){
                int u=x0+(x-x0)*j/d,z=y0+(y-y0)*j/d;
                for(int dy=-1;dy<=1;dy++)pixel(u,z+dy,col);
                pixel(u+1,z,col);
            }
            x0=x;y0=y;t0=a.t;
        }
        lv_obj_invalidate(graphs[k]);
    }
    details();
}
void scrub(int x,int){
    totals=false;
    int dx=clamp(x-42,0,pxWide-1);
    pin=dx>=pxWide-7?-1:left+(right-left)*dx/(pxWide-1);
    details();
}
string csv(string s){
    if(!s.empty()&&strchr("=+-@",s[0]))s="'"+s;
    string out="\"";for(char c:s){if(c=='"')out+='"';out+=c;}return out+'"';
}
void save(){
    if(history.empty()||!mounted()||freemb(TF)<8){runtime::hint("请检查记录与 TF 卡可用空间");return;}
    int rootfd=open(TF,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if(rootfd<0){runtime::hint("无法访问 TF 卡");return;}
    mkdirat(rootfd,"PowerLogs",0755);
    int dir=openat(rootfd,"PowerLogs",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    close(rootfd);
    if(dir<0){runtime::hint("无法访问 PowerLogs");return;}
    string file="energy-"+to_string(time(nullptr))+"-"+to_string(nowms()%100000)+".csv";
    int fd=openat(dir,file.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
    if(fd<0){close(dir);runtime::hint("写入失败");return;}
    FILE*f=fdopen(fd,"w");bool ok=false;
    if(f){
        fputs("\xef\xbb\xbf" "time,monotonic_ms,mV,mA,net_mW,level_percent,screen,cores,MHz,cpu_percent,running,foreground,background,online_mask,policy_kHz,limit_kHz,peak_cpu_percent,pvtpll_count,soc_mC,battery_source,key_source,m0_warning,wifi_state,schedule,full,reserve\n",f);
        for(auto&a:history){
            fprintf(f,"%s,%lld,",clockAt(a.t,true).c_str(),(long long)a.t);
            if(a.ok)fprintf(f,"%.3f,%.2f,%.3f,",a.uv/1000.,a.ua/1000.,double(a.uv)*a.ua/1e9);
            else fputs(",,,",f);
            if(a.percent>=0)fprintf(f,"%d",a.percent);
            fprintf(f,",%s,%d,%d,",a.sleep?"off":"on",a.cores,a.mhz);
            if(a.busy>=0)fprintf(f,"%d",a.busy);
            fprintf(f,",%d,%s,%s,%d,%d,%d,",a.apps->count,csv(a.apps->front).c_str(),csv(a.apps->background).c_str(),a.mask,a.khz,a.capKhz);
            if(a.peakLoad>=0)fprintf(f,"%d",a.peakLoad);
            fputc(',',f);
            if(a.osc)fprintf(f,"%d",a.osc);
            fputc(',',f);
            if(a.temp!=-1)fprintf(f,"%d",a.temp);
            fputs(a.viaM0?",M0":a.ok?",Linux":",",f);
            fputs(a.keyM0?",M0,":",Linux,",f);
            if(a.warning>=0)fprintf(f,"%d",a.warning);
            fprintf(f,",%s,%s,%d,%d\n",a.radio,a.schedule,a.full,a.reserve);
        }
        ok=!ferror(f)&&fflush(f)==0&&fsync(fd)==0;
        if(fclose(f))ok=false;
    }else close(fd);
    if(!ok)unlinkat(dir,file.c_str(),0);
    close(dir);
    runtime::hint(ok?"已导出全部记录至 TF 卡 / PowerLogs":"写入失败，请检查 TF 卡");
}
void view(){
    heading("功耗分析");
    pill(90,64,76,52,"汇总",[]{totals=!totals;details();});
    pill(371,64,89,52,"导出",save);
    for(int i=0;i<3;++i){
        pill(20+i*149,136,140,50,i==0?"10 分钟":i==1?"1 小时":"24 小时",[i]{period=i;pin=-1;render();},i==period?BLUE:WHITE,i==period?212:32);
    }
    style::card(20,201,440,410,32);
    for(int k=0;k<3;k++){
        int y=209+k*118;
        keys[k]=label(41,y,180,37,"",17,SOFT,0);
        values[k]=label(204,y,235,37,"",17,WHITE,2);
        planes[k].resize(pxWide,pxTall);
        graphs[k]=imageAt(240,y+75,planes[k]);
        cursor[k]=block(41,y+37,2,pxTall,0,WHITE,185);
    }
    started=label(42,563,108,37,"",16,SOFT,0);
    ended=label(324,563,114,37,"",16,SOFT,2);
    label(139,563,203,37,"拖动对照各项",16,SOFT);
    action(37,206,406,351,{},scrub);
    style::card(20,623,440,178,31);
    clockLabel=label(42,627,396,41,"",18,0x89e3cb,0);
    focus=label(42,668,396,38,"",19,WHITE,0);
    bg=label(42,707,396,36,"",18,WHITE,0);
    cpuLine=label(42,747,396,38,"",17,SOFT,0);
    action(20,623,440,178,[]{totals=false;pin=-1;details();});
    paint();
}
void tick(int64_t t){
    balance(t);
    bool livePage=page==DEVICE&&!asleep;
    if(t<nextSample&&(!livePage||t<nextLive))return;
    auto a=readSample(t);
    if(livePage){nextLive=t+1000;live(a);}
    if(t<nextSample)return;
    nextSample=t+5000;
    a.apps=activity();
    history.push_back(a);
    while(history.size()>20000||history.front().t<t-86400000)history.pop_front();
    if(qa)fprintf(stderr,"power sample awake=%d cores=%d mhz=%d load=%d ua=%d count=%d\n",!a.sleep,a.cores,a.mhz,a.busy,a.ua,a.apps->count);
    if(!asleep&&page==POWER_LOG)paint();
}
}
