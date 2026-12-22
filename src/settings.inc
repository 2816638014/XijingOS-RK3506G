namespace settings {
bool fromSettings=false;
void start(){fromSettings=false;openPage(SETTINGS);}
void draw(){
    heading("设置");
    style::card(20,143,440,128,34);
    block(40,165,79,79,26,BLUE,190);icon(79,204,"gear",56);
    label(139,160,195,48,"汐境 OS",30,WHITE,0);
    label(320,165,94,38,"运行记录",18,SOFT,2);icon(433,184,"arrow",24);
    label(139,209,295,38,"RK3506G2    ·    "+memoryInfo(),16,SOFT,0);
    action(20,143,440,128,[]{openPage(ACTIVITY);});
    auto item=[](int i,string image,string title,string status,int color,Fn fn){
        int y=286+i*64+(i>=4?14:0);
        if(i%4==0)style::card(20,y,440,256,31);
        else block(98,y,338,1,0,WHITE,24);
        block(40,y+11,42,42,14,color,222);
        if(image=="lock"){
            auto loop=block(53,y+18,16,20,8,WHITE,0);
            lv_obj_set_style_border_width(loop,3,0);
            lv_obj_set_style_border_color(loop,lv_color_hex(WHITE),0);
            block(50,y+29,22,16,5,WHITE);
            block(59,y+34,4,6,2,color);
        }else icon(61,y+32,image,30);
        label(101,y,161,64,title,21,WHITE,0);label(251,y,160,64,status,16,SOFT,2);
        icon(433,y+32,"arrow",24);
        action(22,y,436,64,[fn]{fromSettings=true;fn();});
    };
    item(0,"wifi","无线网络",online()?(ssid.empty()?"未连接":ssid):"已关闭",0x3886ef,netPage);
    item(1,"sun","显示与声音",to_string(bright)+"%  /  "+to_string(volume)+"%",0xf0963c,[]{under=SETTINGS;openPage(PANEL);});
    item(2,"lock","锁屏与通知","息屏与桌宠",0x9064dc,[]{openPage(LOCK_PREFS);});
    item(3,"photo","壁纸与外观","主题和动画",0xef6189,[]{openPage(THEME);});
    item(4,"gear","USB 连接","传输与调试",0x7969da,[]{fromSettings=false;usbMenu();});
    item(5,"files","应用管理",to_string(apps().size())+" 个应用",0x4678e8,[]{shop::enter(1);});
    item(6,"light","电池与存储",battery::sample().text()+"%",0x17ac8c,[]{openPage(DEVICE);});
    item(7,"timer","单指操作","查看手势",0x71819d,[]{openPage(GUIDE);});
}
void lockSave(bool e,bool m,bool p,int t){
    string path=guard::path(),tmp=path+".new";
    ofstream out(tmp);
    out<<e<<" "<<m<<" "<<p<<" "<<t<<"\n";out.close();
    if(!out||rename(tmp.c_str(),path.c_str())){runtime::hint("设置未保存");return;}
    guard::load();render();
}
void lockPrefs(){
    using namespace guard;
    heading("锁屏与通知");
    auto toggleRow=[](int y,string title,string note,bool on,Fn fn){
        style::card(20,y,440,112,30);
        label(44,y+9,277,46,title,22,WHITE,0);
        label(44,y+54,370,42,note,17,SOFT,0);
        block(352,y+20,80,40,20,on?0x2ec798:WHITE,on?220:50);
        block(on?396:356,y+24,32,32,16,WHITE);
        action(21,y,438,112,fn);
    };
    toggleRow(145,"唤醒后上滑解锁","防止误触，无密码保护",enabled,[]{lockSave(!enabled,media,preview,timeout);});
    toggleRow(273,"锁屏媒体控制","显示曲名及播放按钮",media,[]{lockSave(enabled,!media,preview,timeout);});
    toggleRow(401,"通知预览","关闭时只显示未读条数",preview,[]{lockSave(enabled,media,!preview,timeout);});
    style::card(20,529,440,164,30);
    label(44,536,228,55,"自动息屏与桌宠",22,WHITE,0);
    label(44,593,355,40,"桌面 "+(stand::desktop?to_string(stand::desktop)+" 秒":"从不")+"    锁屏 "+(timeout?to_string(timeout)+" 秒":"从不"),18,SOFT,0);
    label(44,635,369,38,stand::delay?"插电闲置 "+to_string(stand::delay)+" 秒进入桌宠":"插电自动进入已关闭",17,SOFT,0);
    icon(428,607,"arrow",24);
    action(20,529,440,164,[]{openPage(STAND_PREFS);});
    style::card(20,709,440,96,30);
    label(44,713,164,46,"充电动画",22,WHITE,0);
    label(44,753,192,37,"插电时显示 3 秒",16,SOFT,0);
    pill(236,730,100,54,"预览",charge::preview);
    block(352,737,80,40,20,charge::enabled?0x2ec798:WHITE,charge::enabled?220:50);
    block(charge::enabled?396:356,741,32,32,16,WHITE);
    action(340,709,120,96,[]{
        string next=charge::enabled?"0":"1";
        write1(charge::prefs(),next);
        if(read1(charge::prefs())!=next){runtime::hint("设置未保存");return;}
        charge::enabled=!charge::enabled;render();
    });
}
void standPrefs(){
    heading("自动息屏与桌宠");
    auto save=[](bool boot,int d,int t){
        string path=stand::path(),tmp=path+".new";
        ofstream out(tmp);out<<boot<<" "<<d<<" "<<t<<"\n";out.close();
        if(!out||rename(tmp.c_str(),path.c_str())){runtime::hint("设置未保存");return;}
        stand::load();render();
    };
    auto row=[&](int y,string title,int selected,int type){
        style::card(20,y,440,142,28);
        label(43,y+6,398,56,title,21,WHITE,0);
        int i=0;
        for(int n:{15,30,60,120,300,0}){
            if(type==1&&n>60)continue;
            int w=type==1?103:69;
            string text=!n?(type==2?"关闭":"从不"):n<60?to_string(n)+"秒":to_string(n/60)+"分";
            pill(33+i++*w,y+67,w-4,54,text,[=]{
                if(type==1)lockSave(guard::enabled,guard::media,guard::preview,n);
                else save(stand::startup,type==2?n:stand::delay,type==0?n:stand::desktop);
            },selected==n?BLUE:WHITE,selected==n?220:36);
        }
    };
    row(137,"桌面自动息屏",stand::desktop,0);
    row(291,"锁屏自动息屏",guard::timeout,1);
    row(445,"插电后桌面闲置进入桌宠",stand::delay,2);
    style::card(20,601,440,104,27);
    label(42,605,300,50,"开机进入澪音桌宠",21,WHITE,0);
    label(42,652,330,42,"只在开机时启动一次",17,SOFT,0);
    pill(348,626,92,54,stand::startup?"已开":"已关",[=]{
        save(!stand::startup,stand::delay,stand::desktop);
    },stand::startup?BLUE:WHITE,stand::startup?220:36);
    label(33,715,420,35,"应用前台保持亮屏，按电源键可息屏",17,SOFT,1);
    label(33,752,420,35,"外接电源时优先按桌宠计时",17,SOFT,1);
}
void device(){
    heading("电池与存储");
    energy::summary();
    auto volume=[](int i,string name,string path,int color){
        struct statvfs s{};int y=390+i*101;
        style::card(20,y,440,89,28);label(43,y+4,180,54,name,21,WHITE,0);
        if((path==TF&&!mounted())||statvfs(path.c_str(),&s)||!s.f_blocks){
            label(250,y+4,180,54,"未挂载",19,SOFT,2);return;
        }
        long long free=(long long)s.f_bavail*s.f_frsize,total=(long long)s.f_blocks*s.f_frsize;
        label(200,y+4,230,54,"可用 "+shop::sizeText(free),18,SOFT,2);
        block(43,y+63,390,10,5,WHITE,45);
        block(43,y+63,max(2,int((total-free)*390/total)),10,5,color);
    };
    volume(0,"应用空间","/userdata",BLUE);volume(1,"机内缓存","/oem",0xf6bc63);volume(2,"TF 卡",TF,0x67e0b8);
    pill(80,713,320,68,"管理应用与缓存",[]{shop::enter(1);},BLUE,224);
}
void guide(){
    heading("单指操作");
    const char* lines[][2]={{"拾光相册","双击缩放，放大后拖动查看细节"},{"流影视频","左右滑动定位，松手后跳转"},{"视频两侧","左半区上下调亮度，右半区调音量"},{"返回上一级","从左右边缘向内滑动后松手"},{"回桌面与多任务","底边上滑回桌面，停住进入多任务"},{"游戏防误触","屏蔽系统手势，短按电源键退出"}};
    int y=140;
    for(auto &s:lines){style::card(20,y,440,84,27);label(44,y+2,400,42,s[0],21,WHITE,0);label(44,y+41,400,36,s[1],18,SOFT,0);y+=93;}
    style::card(20,704,440,91,28);
    label(44,708,300,45,"轻点底条回桌面",21,WHITE,0);
    label(44,750,309,35,"关闭可防误触，仍可上滑",17,SOFT,0);
    block(352,730,80,40,20,journal::tapHome?0x2ec798:WHITE,journal::tapHome?220:50);
    block(journal::tapHome?396:356,734,32,32,16,WHITE);
    action(20,704,440,91,[]{
        string next=journal::tapHome?"0":"1";
        write1(journal::tapFile,next);
        if(read1(journal::tapFile)!=next){runtime::hint("设置未保存");return;}
        journal::tapHome=!journal::tapHome;render();
    });
}
#include "activity.inc"
}
