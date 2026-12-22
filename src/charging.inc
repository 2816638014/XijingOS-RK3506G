// One short-lived LVGL layer. No animation tasks, decoded frames or timers
// survive dismissal. During a sleeping preview only the DRM panel is resumed.
#include "charge_source.hpp"
namespace charge {
constexpr int cy=344,radius=141,period=1024;
constexpr float tau=6.283185307f;
constexpr int life=3000;
bool skipTouch=false,contact=false,panelOnly=false,demo=false,pending=false;
Obj picture,caption,numberText;
Bitmap scene;
struct Pixel{uint32_t index,base,lit;uint16_t angle;};
vector<Pixel> rim;
int value,frames;
int64_t started,drawAt,sampleAt;
Obj dots[24];
int mix(int a,int b,int alpha){return style::shade(a,b,clamp(alpha,0,256));}
int percent(){
    int n=battery::sample().percent;
    if(qa)n=energy::number("/run/charge-percent.qa",n);
    return n>=0&&n<=100?n:-1;
}
string title(){
    auto s=battery::state(battery::sample());
    if(qa&&exists("/run/charge-status.qa"))s=read1("/run/charge-status.qa");
    if(s=="Full")return "已充满";
    if(s=="Charging")return "正在充电";
    if(demo&&s=="Discharging")return "充电动画预览";
    return "电源已接入";
}
// Bake the field and the rim geometry once. Only the thin luminous band
// changes each frame. Angle zero is twelve o'clock.
void prepare(){
    scene.resize(W,H);
    rim.reserve(24000);
    for(int y=0;y<H;++y){
        float dy=y-cy;
        for(int x=0;x<W;++x){
            float dx=x-240;
            float d=sqrtf(dx*dx+dy*dy),dr=d-radius;
            int base=mix(0x020610,0x08354b,int(224.f/(1+(dr*dr)*.00024f)));
            if(dr<0)base=mix(base,0x021424,int(min(232.f,-dr*6)));
            if(y>526){
                float u=(y-526)/328.f;
                float flare=dx/(12+u*u*91);
                base=mix(base,0x04c7cb,int(157*u*u/(1+flare*flare)));
                float line=y-826-dx*dx*.00057f;
                base=mix(base,0x78ffef,int(236.f/(1+line*line*.0038f+dx*dx*.00019f)));
                if(line>0)base=mix(base,0x03243a,int(min(240.f,line*13)));
            }
            int i=y*W+x;
            if(abs(dr)<42){
                int hue=mix(0x42ff9d,0x23caff,int(128+dx*.6f+dy*.51f));
                float edge=abs(dr);
                base=mix(base,hue,int(78.f*min(1.f,(42-edge)/17)/(1+dr*dr*.005f)));
                if(abs(edge-16)<1.15f)base=mix(base,hue,int(93*(1.15f-abs(edge-16))));
                if(edge<12){
                    int a=int((atan2f(dx,-dy)/tau+1)*period)&(period-1);
                    float core=clamp(7.45f-edge,0.f,1.f);
                    base=mix(base,0x1b5063,int(175*core));
                    int light=mix(base,hue,int(145.f*min(1.f,(12-edge)/5)/(1+dr*dr*.007f)));
                    light=mix(light,mix(hue,0xdcffff,int(75.f/(1+(dr+4)*(dr+4)))),int(255*core));
                    rim.push_back({uint32_t(i),uint32_t(base),uint32_t(light),uint16_t(a)});
                }
            }
            scene.pix[i]=base;
        }
    }
}
void paint(int ms){
    ++frames;
    float q=1-clamp(ms/820.f,0.f,1.f);
    int fill=value<0?0:int((1-q*q*q)*value*period/100);
    int head=(ms*period/1480)%period;
    int light[period];
    for(int a=0;a<period;++a){
        int delta=(head-a+period)%period;
        int dist=delta>period-26?(period-delta)*4:delta;
        light[a]=style::motion?max(0,176-dist*dist/55):0;
    }
    for(auto&p:rim){
        bool on=p.angle<fill;
        int c=on?p.lit:p.base;
        int v=light[p.angle];
        if(v)c=mix(c,0xeeffff,on?v:v/4);
        scene.pix[p.index]=c;
    }
    lv_area_t area={84,cy-155,396,cy+155};
    lv_obj_invalidate_area(picture,&area);
    for(int i=0;i<24;++i){
        int span=1050+(i*431)%1370;
        float f=float((ms+i*271)%span)/span;
        float u=1-f;
        float x=240+(float((i*157)%241)-120)*(.48f+.52f*u)+sinf(tau*f+i)*u*17;
        float y=825-340*f;
        int alpha=int(215*min(1.f,min(f*5,u*5)));
        lv_obj_set_pos(dots[i],int(x),int(y));
        lv_obj_set_style_bg_opa(dots[i],alpha,0);
    }
}
void close(bool repark=true){
    if(!sheet)return;
    if(panelOnly&&repark){
        write1(blankPath,"4");
        displayPower(true,true);
    }
    fprintf(stderr,"charge end sleep=%d repark=%d ms=%lld frames=%d\n",panelOnly,panelOnly&&repark,(long long)(nowms()-started),frames);
    lv_obj_delete(sheet);sheet=nullptr;
    scene=Bitmap{};vector<Pixel>().swap(rim);
    panelOnly=false;demo=false;
    lv_obj_invalidate(root);
}
void show(bool preview){
    if(sheet||powerSheet||shutting||pwrHeld||cable::sheet||runtime::gameMode()||exists("/run/g2-low"))return;
    if(!preview&&(!enabled||(!asleep&&!guard::sheet&&playingMovie)))return;
    if(runtime::freeKB()<15500){if(preview)runtime::hint("可用内存不足");return;}
    auto begin=nowms();
    demo=preview;panelOnly=asleep;
    value=percent();frames=0;
    prepare();
    sheet=block(0,0,W,H,0,0x020610,255,lv_layer_top());
    picture=imageAt(240,427,scene,0,sheet);
    for(int i=0;i<24;++i){
        int size=i%7==0?8:i%3==0?5:3;
        dots[i]=block(240,820,size,size,5,i%2?0x53ebff:0x92ffdd,0,sheet);
    }
    auto bolt=icon(240,cy-67,"charge",42,sheet);
    lv_obj_set_style_image_recolor(bolt,lv_color_hex(0x60ffbf),0);
    lv_obj_set_style_image_recolor_opa(bolt,255,0);
    numberText=label(109,cy-43,262,98,value<0?"--":to_string(value)+"%",-69,WHITE,1,sheet);
    caption=label(115,cy+55,250,46,title(),21,0x8fffe3,1,sheet);
    if(demo)label(30,72,420,45,"动效预览",19,0x95cbd9,1,sheet);
    paint(style::motion?0:1100);
    int restore=panelOnly?primeBacklight():0;
    if(panelOnly)displayPower(false,true);
    lv_refr_now(nullptr);
    if(panelOnly)unblankBacklight(restore);
    started=nowms();drawAt=started+33;sampleAt=started+600;
    fprintf(stderr,"charge show sleep=%d preview=%d percent=%d init=%lld\n",panelOnly,demo,value,(long long)(started-begin));
}
void preview(){show(true);}
void animate(int64_t t){
    if(!sheet)return;
    if(t-started>=life||powerSheet||shutting||runtime::gameMode()){close();return;}
    if(t>=sampleAt){
        sampleAt=t+750;
        int n=percent();
        if(n!=value){value=n;change(numberText,n<0?"--":to_string(n)+"%");if(!style::motion)paint(1100);}
        change(caption,title());
    }
    if(style::motion&&t>=drawAt){drawAt=t+33;paint(int(t-started));}
}
ChargeSource source;
int observe(int64_t t,const string&usb,bool configured){
    static int64_t until=0;
    int ua=energy::number(BAT+"current_now",INT_MIN);
    int input=ChargeSource::classify(ua,usb=="USB=1",configured);
    if(qa){
        auto test=read1("/run/charge-input.qa");
        if(test=="0"||test=="1")input=test=="1";
    }
    int edge=source.update(t,input);
    if(edge>=0){
        fprintf(stderr,"charge edge=%d sleep=%d ua=%d configured=%d\n",edge,asleep,ua,configured);
        if(!edge){until=0;if(sheet&&!demo)close();}
        else if(enabled&&!runtime::gameMode()&&(asleep||guard::sheet||!playingMovie))until=t+1400;
    }
    if(until&&t>=until)until=0;
    if(until&&input==1&&!sheet&&!contact&&!dragging&&!slideActive()&&!powerSheet&&!pwrHeld&&!cable::sheet){
        until=0;show(false);
    }
    pending=enabled&&((source.candidate==1&&source.stable==0)||until);
    return edge;
}
}
