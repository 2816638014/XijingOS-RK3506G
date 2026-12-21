
namespace cable{
Obj sheet;
int pressed=-1;
int64_t next=0,expires=0,absent=0;
pid_t worker=0;
bool shown=false,card=false,dirty=false;
bool recovering=false;
const char*modes[]={"adb","dual","mtp","charge"};
const char*names[]={"ADB 调试","文件传输 + ADB","仅文件传输","仅充电"};
const char*notes[]={"保留电脑调试权限","MTP 传文件，同时调试","关闭调试，使用 MTP","关闭 USB 数据连接"};
string mode(){string s=read1("/run/glass-usb.mode");return s.empty()?"adb":s;}
void close(){
    if(sheet)lv_obj_delete(sheet);
    sheet=nullptr;pressed=-1;
}
void notify(string text){
    Obj o=block(34,78,412,62,29,INK,243,lv_layer_top());
    label(0,0,412,62,text,19,WHITE,1,o);lv_obj_delete_delayed(o,2400);
}
void choose(){
    close();
    if(worker>0){notify("正在切换 USB 模式");return;}
    string m=mode();
    sheet=block(0,0,W,H,0,0x040b24,162,lv_layer_top());
    Obj card=block(18,155,444,636,49,0x152641,251,sheet);
    block(186,15,72,5,3,WHITE,85,card);
    label(28,31,388,59,"USB 连接",30,WHITE,0,card);
    label(28,88,388,38,"本次连接有效  ·  仅连接可信电脑",18,SOFT,0,card);
    for(int i=0;i<4;i++){
        int y=140+i*98;bool selected=m==modes[i];
        block(19,y,406,88,25,selected?BLUE:WHITE,selected?177:23,card);
        label(41,y+5,315,43,names[i],22,WHITE,0,card);
        label(41,y+45,340,34,notes[i],17,SOFT,0,card);
        block(366,y+27,34,34,17,WHITE,selected?76:39,card);
        if(selected)icon(383,y+44,"check",25,card);
    }
    label(0,546,444,63,"完成",22,SOFT,1,card);
    expires=nowms()+18000;
}
void apply(int i){
    if(worker>0)return;
    worker=fork();
    if(!worker){
        int fd=open("/tmp/glass-usb.log",O_CREAT|O_TRUNC|O_WRONLY,0600);
        if(fd>=0){dup2(fd,1);dup2(fd,2);}
        execl("/usr/bin/glass-usb","glass-usb",modes[i],nullptr);_exit(2);
    }
    dirty=false;card=mounted();if(worker>0)notify("正在切换 USB 模式");
}
void touch(int x,int y,bool down){
    int n=(x<37||x>=443||y<295||y>680)?-2:(y-295)/98;
    if(down){if(pressed==-1)pressed=n;else if(pressed!=n)pressed=-3;return;}
    int k=pressed;close();if(k!=n||n<0||n>=4)return;
    if(mode()!=modes[n]||((n==1||n==2)&&dirty))apply(n);
}
// DWC2's frame number changes while the host is sending SOFs. A stale
// "configured" alone must never cause a running USB session to be reset.
int hostFrame(){
    const char* path="/sys/kernel/debug/usb/ff740000.usb/state";
    if(read1("/sys/devices/platform/ff740000.usb/power/runtime_status")!="active")return -1;
    unsigned status;
    if(sscanf(read1(path).c_str(),"DCFG=%*x, DCTL=%*x, DSTS=%x",&status)!=1)return -1;
    return (status>>8)&0x3fff;
}
void observeLink(int edge,bool configured){
    static int stopped=-1;
    static bool verify=false;
    if(qa||worker>0||!configured){stopped=-1;verify=false;return;}
    if(edge==0){
        stopped=mode()=="adb"?hostFrame():-1;verify=false;
    }else if(edge==1){
        // Only recover the existing ADB-only connection, never switch
        // mode or interrupt MTP because of a battery reading.
        verify=stopped>=0&&hostFrame()==stopped;
    }else if(verify){
        verify=false;
        if(stopped>=0&&hostFrame()==stopped&&mode()=="adb"&&
           read1("/run/.usb_funcs")=="adb"&&!exists("/run/glass-usb.busy")){
            fprintf(stderr,"charge USB frame stalled, rebind adb\n");
            apply(0);recovering=worker>0;
        }
        stopped=-1;
    }
}
void tick(int64_t t){
    if(t<next)return;next=t+350;
    if(worker>0){
        int st=0;if(waitpid(worker,&st,WNOHANG)==0)return;worker=0;
        if(recovering){fprintf(stderr,"charge USB rebind status=%d\n",st);recovering=false;}
        else if(st)notify("切换失败，请检查连接");
        else for(int i=0;i<4;i++)if(mode()==modes[i])notify(names[i]);
    }
    if(sheet&&t>=expires)close();
    string usb=read1("/sys/class/extcon/extcon0/state");
    bool configured=read1("/sys/class/udc/ff740000.usb/state")=="configured";
    int edge=charge::observe(t,usb,configured);
    observeLink(edge,configured);
    if(edge==0&&!qa){
        close();shown=false;unlink("/run/glass-usb.prompt");
    }
    if(usb=="USB=0"){
        if(!absent)absent=t;
        if(t-absent<1100)return;
        if(shown){close();shown=false;}
        unlink("/run/glass-usb.prompt");
        if(mode()!="adb")apply(0);
        return;
    }
    absent=0;
    if(!qa&&(charge::source.stable==0||recovering))return;
    bool tf=mounted();
    if(!shown&&!asleep&&!guard::sheet&&!powerSheet&&!charge::sheet&&!charge::pending&&!charge::skipTouch&&!charge::contact&&configured){
        shown=true;card=tf;
        if(!exists("/run/glass-usb.prompt")){
            write1("/run/glass-usb.prompt","1");if(!powerSheet&&!asleep&&!dragging&&!runtime::gameMode())choose();
        }
    }
    if(shown&&tf!=card){
        if(mode()=="dual"||mode()=="mtp"){
            dirty=true;card=tf;if(!asleep&&!powerSheet)notify("存储已变化，请重新选择 USB 模式");
        }else card=tf;
    }
}
}
void usbMenu(){cable::choose();}
namespace swipe{
Obj pill,txt;
int style;
void hide(){if(pill)lv_obj_delete(pill);pill=nullptr;}
void update(int x,int y,int dx,int dy){
    int type=0,n=0,goal=62;
    if(y<69&&dy>9&&page!=PANEL){type=3;n=dy;goal=60;}
    else if(y>=782&&dy<-9&&-dy>abs(dx)){type=4;n=-dy;goal=65;}
    else if(page==PANEL&&dy<-9){type=5;n=-dy;goal=66;}
    else if(page!=HOME&&abs(dx)>abs(dy)&&((x<36&&dx>9)||(x>443&&dx< -9))){type=dx>0?1:2;n=abs(dx);}
    if(!type){hide();return;}
    bool ok=n>goal;int side=type<=2;
    if(pill&&style!=type)hide();
    if(!pill){
        style=type;
        pill=frost(block(0,0,166,60,30,INK,205,lv_layer_top()));
        icon(30,30,type==1?"arrow":type==2?"back":type==3?"down":"up",31,pill);
        txt=label(47,0,107,60,"",18,WHITE,1,pill);
    }
    lv_obj_set_style_bg_color(pill,lv_color_hex(ok?0x227bde:INK),0);
    int a=clamp(n*140/goal,12,140);
    int xx=side?(type==1?a-142:W-a-24):157;
    lv_obj_set_pos(pill,xx,side?clamp(y-30,61,730):type==3?min(n,82)-12:780-min(n,64));
    change(txt,ok?(type==3?"松开下拉":type==4?"松开回桌面":type==5?"松开收起":"松开返回"):
        type==4?"停留多任务":type==3?"控制中心":type==5?"收起":"返回");
}
void finish(){
    if(pill){lv_obj_delete_delayed(pill,155);pill=nullptr;}
}
}
