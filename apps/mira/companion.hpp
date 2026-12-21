// Included inside the plugin's anonymous namespace.
namespace pet {
O clockText,dateText,bubble,reply,ball,hearts[6];
bool stroking=false,drag=false,slid=false,custom=false;
int orbX=385,orbY=563,originX,originY,dx,dy,tipX=240,tipY=100;
int step=-1,lean=0,heart=0,sequence=0;
int64_t idle=0,release=0,lastStep=0,lastHeart=0,sayUntil=0,second=-1;
struct Spark{int64_t time=0;int x,y;};
Spark sparks[6];
string message,intro;
int64_t introUntil=0,nextLine=0;
int patIndex=0,faceIndex=0,bodyIndex=0;
void reset(){
    stroking=drag=false;idle=sound::now();step=-1;release=sayUntil=0;
    preview=0;lean=0;second=-1;
    nextLine=idle+60000;
    for(auto&s:sparks)s.time=0;
}
void say(const string&text){message=text;sayUntil=sound::now()+2300;}
struct Image{
    vector<uint32_t> data;
    lv_image_dsc_t img{};
    void init(int w,int h){
        data.resize(w*h);img.header.magic=LV_IMAGE_HEADER_MAGIC;
        img.header.cf=LV_COLOR_FORMAT_ARGB8888;img.header.w=w;img.header.h=h;
        img.header.stride=w*4;img.data_size=data.size()*4;img.data=(uint8_t*)data.data();
    }
    O put(O parent,int x,int y){
        auto p=lv_image_create(parent);lv_image_set_src(p,&img);lv_obj_set_pos(p,x,y);
        lv_obj_remove_flag(p,LV_OBJ_FLAG_CLICKABLE);return p;
    }
}sky,spark,orb;
uint32_t blend(int a,int b,float t){
    int c=0;
    for(int i:{0,8,16})c|=int(((a>>i)&255)*(1-t)+((b>>i)&255)*t+.5f)<<i;
    return c;
}
void graphics(){
    if(!spark.data.empty())return;
    spark.init(28,26);
    for(int y=0;y<26;y++)for(int x=0;x<28;x++){
        float a=(x-13.5f)/11.f,b=(12-y)/10.f,z=a*a+b*b-1;
        if(z*z*z<=a*a*b*b*b)spark.data[y*28+x]=0xff000000|blend(0xffe3f6,role.heart,y/26.f);
    }
    orb.init(72,72);
    for(int y=0;y<72;y++)for(int x=0;x<72;x++){
        float r=hypotf(x-35.5f,y-35.5f);
        int c=blend(lavender,blend(panel,lavender,.45f),min(1.f,(x+y)/119.f));
        if(r>31)c=0xe2e0ff;
        if(hypotf(x-36,(y-34)*1.15f)<18||(x>22&&x<32&&y>=44&&y<76-x))
            c=(y>=31&&y<=36&&(abs(x-27)<3||abs(x-36)<3||abs(x-45)<3))?0x8872e8:0xffffff;
        orb.data[y*72+x]=uint32_t(clamp((34-r)*255.f,0.f,255.f))<<24|c;
    }
}
// Night lake below the portrait. Generate once; only the clock and reactions update.
void night(){
    if(!sky.data.empty())return;
    sky.init(480,275);
    uint32_t seed=737;
    auto rand01=[&](){seed=seed*1664525+1013904223;return float(seed>>8)/16777216;};
    for(int x=0;x<480;x++){
        float far=169+13*sinf(.02f*x)+4*sinf(.063f*x)+2*sinf(.142f*x)+rand01();
        float near=186-26*cosf(.013f*x)+5*sinf(.075f*x)+rand01()*2;
        for(int y=0;y<275;y++){
            float u=min(1.f,y/192.f);
            int c=blend(panel,role.horizon,u*u*u);
            if(y>far)c=blend(panel,lavender,.23f);
            if(y>near)c=panel;
            if(y>204)c=blend(blend(dark,lavender,.34f),dark,(y-205)/70.f);
            if(y>=205&&y%4==0&&abs(x-246)<(y-190)*rand01()*2)c=blend(c,0xffbbcf,.31f*rand01());
            if(y>45&&y<far&&abs(x-240)>111&&rand01()<.0025f)c=0xffedd9;
            if(y>190&&y<204&&rand01()<.014f)c=0xffd8ab;
            sky.data[y*480+x]=(uint32_t(min(255,y*7))<<24)|c;
        }
    }
}
void decorations(O parent){
    graphics();
    bubble=box(parent,44,329,392,52,dark,26,0,224);
    reply=label(bubble,6,11,380,"",19,white,true);
    lv_obj_add_flag(bubble,LV_OBJ_FLAG_HIDDEN);
    for(auto&o:hearts){
        o=spark.put(parent,0,0);lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);
    }
}
void stand(O parent){
    graphics();night();sky.put(parent,0,400);
    clockText=label(parent,0,442,480,"",-65,white,true);
    dateText=label(parent,0,522,480,"",19,0xfff1ff,true);
    if(!role.clock)lv_obj_add_flag(clockText,LV_OBJ_FLAG_HIDDEN);
    if(!role.date)lv_obj_add_flag(dateText,LV_OBJ_FLAG_HIDDEN);
    ball=box(parent,orbX,orbY,72,72,0x191831,36,ORB,0);
    orb.put(ball,0,0);
}
void interact(lv_event_t*e,bool isBall){
    auto ev=lv_event_get_code(e);
    if(ev!=LV_EVENT_PRESSED&&ev!=LV_EVENT_PRESSING&&ev!=LV_EVENT_RELEASED&&ev!=LV_EVENT_PRESS_LOST)return;
    if(ev==LV_EVENT_PRESS_LOST){drag=stroking=false;release=sound::now();return;}
    auto dev=lv_indev_active();if(!dev)return;
    lv_point_t pt;lv_indev_get_point(dev,&pt);
    int x=pt.x,y=pt.y-122;
    int64_t now=sound::now();idle=now;
    introUntil=0;nextLine=now+60000;
    if(isBall){
        if(ev==LV_EVENT_PRESSED){originX=x;originY=y;dx=x-orbX;dy=y-orbY;drag=true;slid=false;}
        if(!drag)return;
        if(abs(x-originX)+abs(y-originY)>12)slid=true;
        if(slid){
            orbX=clamp(x-dx,28,380);orbY=clamp(y-dy,24,580);lv_obj_set_pos(ball,orbX,orbY);
        }
        if(ev==LV_EVENT_RELEASED){
            drag=false;
            if(!slid)go(HOME);
        }
        return;
    }
    if(phase!=IDLE)return;
    if(ev==LV_EVENT_RELEASED){
        if(stroking){release=now+430;stroking=false;}
        return;
    }
    if(ev==LV_EVENT_PRESSED){
        if(x<38||x>442)return;
        if(y<172&&x>87&&x<393){
            stroking=true;release=0;lastHeart=0;preview=0;
            if(step<0){step=0;lastStep=now;}
            say(role.pat[patIndex++%role.pat.size()]);
        }else if(y<285&&x>126&&x<354){
            preview=now;say(role.face[faceIndex++%role.face.size()]);
        }else if(y>=285&&y<410){preview=now;say(role.body[bodyIndex++%role.body.size()]);}
        else if(page==PET)say(role.idle[sequence++%role.idle.size()]);
    }
    if(stroking){
        tipX=clamp(x,104,376);tipY=clamp(y,50,175);
        if(now-lastHeart>125){
            sparks[heart]={now,tipX,tipY};heart=(heart+1)%6;lastHeart=now;
        }
    }
}
void overlay(int64_t now){
    if(page==PET&&now/1000!=second){
        second=now/1000;
        time_t t=time(nullptr);tm l{};localtime_r(&t,&l);char b[80];
        strftime(b,sizeof b,"%H:%M",&l);change(clockText,b);
        const char* week[]={"周日","周一","周二","周三","周四","周五","周六"};
        snprintf(b,sizeof b,"%d 月 %d 日     %s",l.tm_mon+1,l.tm_mday,week[l.tm_wday]);change(dateText,b);
    }
    if(page==PET&&!stroking&&!drag&&now>=nextLine){
        nextLine=now+90000;say(role.idle[sequence++%role.idle.size()]);
    }
    if((now<sayUntil||now<introUntil)&&phase==IDLE){
        change(reply,now<introUntil?intro:message);lv_obj_remove_flag(bubble,LV_OBJ_FLAG_HIDDEN);
    }else lv_obj_add_flag(bubble,LV_OBJ_FLAG_HIDDEN);
    if(stroking&&now-lastHeart>290){
        sparks[heart]={now,tipX,tipY};heart=(heart+1)%6;lastHeart=now;
    }
    for(int i=0;i<6;i++){
        auto&s=sparks[i];if(!s.time){lv_obj_add_flag(hearts[i],LV_OBJ_FLAG_HIDDEN);continue;}
        float q=(now-s.time)/780.f;auto o=hearts[i];
        if(q>=1){s.time=0;lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);continue;}
        lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);
        int side=i%2?-1:1;
        lv_obj_set_pos(o,s.x-14+side*(35+int(17*sinf(q*4))),s.y-6-int(q*86));
        lv_obj_set_style_image_opa(o,clamp(int((1-q)*395),0,255),0);
    }
}
bool pat(int64_t now){
    if(step<0)return false;
    if(phase!=IDLE){step=-1;stroking=false;return false;}
    bool done=!stroking&&now>=release;
    if(now-lastStep>=34){
        lastStep=now;
        if(step<6){
            step+=done?-1:1;
            if(step<0){started=now;return false;}
        }else{
            int target=done?0:clamp((tipX-240)/13,-9,9);
            if(done&&lean==0)step=5;
            else lean+=clamp(target-lean,-2,2);
        }
    }
    if(model.petPose(step<6?step:15+lean))lv_obj_invalidate(picture);
    return true;
}
}
