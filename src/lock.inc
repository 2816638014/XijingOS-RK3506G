// The sheet lives outside the active page. A queue change can rebuild the
// player while locked without replacing either the lock or the app beneath it.
namespace guard {
Bitmap wallpaper;
Obj date,timeText,battery,network,prompt,handle,notes,summary,content;
Obj controls,caption,title,play,bar,elapsed,total,previous,following;
int64_t touched=0,refreshAt=0;
int startX,startY,pressed=-1;
bool held=false;
void resume(){
    if(resumeFilm&&av::active)av::paused=false;
    if(playingMovie)av::audioOnly=false;
    if(qa&&playingMovie)fprintf(stderr,"lock video resumed paused=%d elapsed=%d\n",int(av::paused),int(av::elapsed));
    resumeFilm=false;tickAt=0;
}
void clear(){
    held=false;
    if(sheet){lv_obj_delete(sheet);sheet=nullptr;}
    wallpaper=Bitmap{};
}
void unlock(){
    if(style::motion&&runtime::freeKB()>20480)beginSlide(-2);
    clear();resume();lv_obj_invalidate(root);
    if(qa)fprintf(stderr,"lock opened page=%d\n",page);
}
int session(){
    if(!media||!av::active||av::recording)return 0;
    if(runtime::audible()&&runtime::allowScreen())return 2;
    return !playingMovie&&songs::valid()&&track==av::path?1:0;
}
void show(Obj o,bool on){
    if(on==!lv_obj_has_flag(o,LV_OBJ_FLAG_HIDDEN))return;
    if(on)lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);
}
void update(int64_t t){
    if(!sheet||t<refreshAt)return;
    refreshAt=t+500;
    time_t wall=time(nullptr);tm tm{};localtime_r(&wall,&tm);
    char hh[12];snprintf(hh,sizeof hh,"%02d:%02d",tm.tm_hour,tm.tm_min);
    const char* days[]={"日","一","二","三","四","五","六"};
    change(timeText,tm.tm_year>=124?hh:"--:--");
    change(date,tm.tm_year>=124?to_string(tm.tm_mon+1)+"月"+to_string(tm.tm_mday)+"日   星期"+days[tm.tm_wday]:"等待网络校时");
    auto pack=battery::sample();
    string n=pack.text(),state=battery::state(pack);
    change(battery,(state=="Charging"?"充电中  ":state=="Full"?"已充满  ":string())+(n.empty()?"--":n)+"%");
    int v=n.empty()?100:atoi(n.c_str());
    lv_obj_set_style_text_color(battery,lv_color_hex(v<=10?0xff676a:v<=20?0xffd248:WHITE),0);
    change(network,read1("/sys/class/net/wlan0/operstate")=="up"?"Wi-Fi 已连接":"未连接");
    int s=session();
    show(controls,s!=0);
    if(s){
        bool paused=av::paused;
        change(caption,(s==1?titles[MUSIC]:appTitle(runtime::owner))+string(paused?"   ·   已暂停":"   ·   正在播放"));
        change(title,s==1?titleof(track):remoteTitle);
        if(lv_image_get_src(play)!=&tex(paused?"play":"pause").d)src(play,tex(paused?"play":"pause"));
        show(previous,s==1);show(following,s==1);
        int d=av::duration,cur=av::elapsed;
        width(bar,d>0?int(394LL*clamp(cur,0,d)/d):0);
        change(elapsed,stamp(cur));change(total,d>0?stamp(d):"--:--");
    }
    int unread=inbox::unread;
    show(notes,unread>0||alarmAt||av::recording);
    if(av::recording){
        change(summary,"正在录音");change(content,stamp(av::elapsed));
    }else if(alarmAt){
        change(summary,"计时器");change(content,"剩余  "+stamp(remaining));
    }else if(unread>0){
        auto& note=inbox::items.front();
        change(summary,preview?note.title+"   ·   "+note.when:"通知中心");
        change(content,preview?note.body:to_string(unread)+" 条未读通知");
    }
}
void open(){
    touched=nowms();refreshAt=0;
    sheet=block(0,0,W,H,0,0x122447,255,lv_layer_top());
    if(runtime::freeKB()>18432){
        bool custom=!qa&&style::wallpaper==3;
        if(custom){
            wallpaper.resize(W,H);ifstream f(style::wallfile,ios::binary);
            custom=bool(f.read((char*)wallpaper.pix.data(),W*H*4));
        }
        if(!custom)texture("wall",wallpaper);
        if(wallpaper.pix.size()==W*H){
            for(int y=0;y<H;++y){
                int dark=75+max(0,y-240)*95/615;
                for(int x=0;x<W;++x){
                    auto&p=wallpaper.pix[W*y+x];
                    p=style::shade(style::variant(p,style::wallpaper),0x071632,dark);
                }
            }
            imageAt(240,427,wallpaper,0,sheet);
        }
    }
    network=label(28,12,198,40,"",17,WHITE,0,sheet);
    battery=label(246,12,203,40,"",17,WHITE,2,sheet);
    date=label(0,102,W,47,"",23,WHITE,1,sheet);
    timeText=label(0,145,W,139,"",-108,WHITE,1,sheet);
    controls=frost(block(20,339,440,234,38,0x11213d,174,sheet));
    block(23,23,62,62,20,BLUE,209,controls);icon(54,54,"music",48,controls);
    caption=label(101,17,309,34,"",17,SOFT,0,controls);
    title=label(101,49,309,42,"",23,WHITE,0,controls);
    block(23,108,394,6,3,WHITE,50,controls);bar=block(23,108,0,6,3,WHITE,255,controls);
    elapsed=label(23,120,97,30,"",-16,SOFT,0,controls);
    total=label(320,120,97,30,"",-16,SOFT,2,controls);
    block(184,141,72,72,36,WHITE,55,controls);
    play=icon(220,177,"pause",42,controls);
    previous=icon(103,177,"next",40,controls);lv_image_set_rotation(previous,1800);
    following=icon(337,177,"next",40,controls);
    notes=frost(block(20,588,440,104,31,0x11213d,174,sheet));
    block(24,29,46,46,15,BLUE,198,notes);icon(47,52,"list",32,notes);
    summary=label(89,11,321,39,"",18,SOFT,0,notes);
    content=label(89,46,321,43,"",21,WHITE,0,notes);
    handle=block(0,738,W,110,0,0,0,sheet);
    icon(240,14,"up",29,handle);
    prompt=label(0,32,W,46,"上滑解锁",20,WHITE,1,handle);
    block(168,93,144,6,3,WHITE,224,handle);
    update(touched);
    if(qa&&playingMovie)fprintf(stderr,"lock video held paused=%d elapsed=%d\n",int(av::paused),int(av::elapsed));
    if(qa)fprintf(stderr,"lock shown page=%d session=%d unread=%d timeout=%d preview=%d\n",page,session(),inbox::unread,timeout,preview);
}
int button(int x,int y){
    int s=session();if(!s||y<469||y>562)return -1;
    if(abs(x-240)<54)return 1;
    if(s==1&&abs(x-123)<54)return 0;
    if(s==1&&abs(x-357)<54)return 2;
    return -1;
}
void touch(int x,int y,bool down){
    touched=nowms();
    if(down&&!held){
        startX=x;startY=y;held=true;
        pressed=pop&&x>377&&y>245&&y<582?3:button(x,y);
    }
    if(!held)return;
    int rise=startY-y,dx=abs(x-startX);
    bool ok=rise>=86&&rise>dx;
    if(pressed==3){
        if(pop){setvol((502-y)*100/192);hud();}
        held=down;return;
    }
    if(down){
        if(dx>=24||abs(rise)>=24)pressed=-1;
        lv_obj_set_y(handle,738-clamp(rise/3,0,37));
        change(prompt,ok?"松开解锁":"上滑解锁");
        return;
    }
    held=false;
    if(ok){unlock();return;}
    lv_obj_set_y(handle,738);change(prompt,"上滑解锁");
    if(pressed<0||dx>=24||abs(rise)>=24||pressed!=button(x,y))return;
    if(pressed==1)av::paused=!av::paused;
    else songs::advance(pressed==0?-1:1);
    refreshAt=0;
    if(qa)fprintf(stderr,"lock media key=%d paused=%d\n",pressed,int(av::paused));
}
}
