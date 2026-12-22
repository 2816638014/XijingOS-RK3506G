
void heading(string);void library(int);
vector<string> order,recent;
string moving,removing,currentApp;
int64_t heldSince=0;
int pressX=0,pressY=0,moveX=0,moveY=0,widget=0;
bool editing=false,dragging=false;
Obj ghost,memlabel,statline,statbar,chargeText;
const string prefs="/userdata/.glass-layout";
string memoryInfo(){
    ifstream f("/proc/meminfo");string k,u;long n,total=0,avail=0;
    while(f>>k>>n>>u){if(k=="MemTotal:")total=n;if(k=="MemAvailable:"){avail=n;break;}}
    if(!total)return "内存统计中";
    return "已用 "+to_string((total-avail+512)/1024)+" / "+to_string((total+512)/1024)+" MiB";
}
void layout(){
    vector<string> ids=apps();
    for(int i=9;i>=0;i--)if(i!=LIGHT)ids.insert(ids.begin(),"@"+to_string(i));
    order.clear();ifstream f(prefs);string id;if(!(f>>widget)||widget<0||widget>2)widget=0;
    while(f>>id){
        auto p=find(ids.begin(),ids.end(),id);if(p!=ids.end()){order.push_back(id);ids.erase(p);}
    }
    order.insert(order.end(),ids.begin(),ids.end());
}
void saveLayout(){
    ofstream f(prefs+".new");f<<widget<<"\n";
    for(auto&s:order)f<<s<<"\n";
    f.close();if(f)rename((prefs+".new").c_str(),prefs.c_str());
}
void remember(string id){
    recent.erase(remove(recent.begin(),recent.end(),id),recent.end());recent.insert(recent.begin(),id);
    // Only trim inactive history. Never drop an entry for a resident app.
    int stale=0;
    recent.erase(remove_if(recent.begin(),recent.end(),[&](const string&key){
        if(key==id||runtime::findApp(key)||(key=="@6"&&alarmAt)||(key=="@3"&&av::active))return false;
        return ++stale>12;
    }),recent.end());
}
string appTitle(string id){
    if(id=="wifi")return "无线网络";
    return id[0]=='@'?titles[id[1]-'0']:read1(string(APPS)+"/"+id+"/name");
}
void appIcon(string id,int x,int y,int w){
    if(id=="@8"){shop::mark(x,y,w,nullptr);return;}
    if(id=="wifi"){block(x-w/2,y-w/2,w,w,w/4,BLUE);icon(x,y,"wifi",w*3/4);}
    else if(id[0]=='@')icon(x,y,icons[id[1]-'0'],w);
    else if(!thumb(string(APPS)+"/"+id+"/icon.png",x,y,w,w))icon(x,y,"files",w);
}
void netPage(){
    if(playingMovie)runtime::releaseVideo();if(av::recording)av::stop();
    remember("wifi");wifiScroll=0;wifi::scan();openPage(NET);
}
void runApp(string id){
    if(id.empty())return;
    settings::fromSettings=false;browser::launched=false;
    if(shop::locked(id)){runtime::hint("正在管理此应用");return;}
    remember(id);editing=false;
    if(id=="@8"){shop::enter(0,"");return;}
    if(id=="@9"){settings::start();return;}
    if(id=="@4"){browser::start();return;}
    if(runtime::owns(id)){runtime::resume();return;}
    if(id=="wifi"){netPage();return;}
    if(id[0]=='@'){
        int i=id[1]-'0';
        if(i==MUSIC&&!runtime::audible()&&av::active&&!av::recording&&!playingMovie){
            if(songs::valid()&&track==av::path){songs::restoreList();openPage(PLAY);return;}
            kind=MUSIC;scan();indices.clear();
            for(int j=0;j<(int)files.size();j++)if(files[j].kind==MUSIC){if(files[j].path==av::path)selected=indices.size();indices.push_back(j);}
            if(selected<(int)indices.size()&&files[indices[selected]].path==av::path){openPage(PLAY);return;}
        }
        if(i==RECORD||i>FILES){if(i==RECORD){runtime::stop();err.clear();}openPage(i);}else library(i);
        return;
    }
    if(!runtime::room(id))return;
    bool refresh=runtime::findApp(id)&&page==HOME;
    appdir=string(APPS)+"/"+id;appname=appTitle(id);openPage(APP);
    if(refresh&&reopenApp)reopenApp();

}
int slot(int x,int y){
    if(x<16||x>=464||y<401||y>=661)return -1;
    int i=appPage*8+(y-401)/130*4+(x-16)/112;
    return i<int(order.size())?i:-1;
}
void startMoving(){
    heldSince=0;if(page!=HOME)return;
    if(pressY>=264&&pressY<=381){openPage(WIDGET);return;}
    int i=slot(pressX,pressY);if(i<0)return;
    moving=order[i];editing=dragging=true;render();
    ghost=block(moveX-49,moveY-49,98,98,30,WHITE,88,lv_layer_top());
    if(moving=="@8")shop::mark(49,49,78,ghost);
    else if(moving[0]=='@')icon(49,49,icons[moving[1]-'0'],78,ghost);
    else label(0,0,98,98,appTitle(moving),19,WHITE,1,ghost);
}
void endMoving(int x,int y){
    lv_obj_delete(ghost);ghost=nullptr;dragging=false;
    auto from=find(order.begin(),order.end(),moving);int i=slot(x,y);
    if(from!=order.end()&&i>=0){iter_swap(from,order.begin()+i);saveLayout();}
    moving.clear();render();
}
void grid(){
    int pages=max(0,((int)order.size()-1)/8);appPage=clamp(appPage,0,pages);
    for(int i=0;i<8&&i+appPage*8<(int)order.size();i++){
        string id=order[appPage*8+i];int x=72+i%4*112,y=456+i/4*128;
        appIcon(id,x,y,80);label(x-54,y+45,108,36,appTitle(id),19);
        action(x-51,y-46,102,126,[id]{if(!editing)runApp(id);});
        if(editing&&id[0]!='@'){
            block(x-54,y-51,35,35,18,0xf65660);icon(x-36,y-34,"cancel",20);
            action(x-58,y-57,53,51,[id]{shop::manage(id);});
        }
    }
    if(editing){
        block(18,61,444,74,32,INK,240);
        pill(28,71,122,54,"小组件",[]{openPage(WIDGET);});
        label(151,70,182,56,"拖动图标换位",18);
        pill(340,71,110,54,"完成",[]{editing=false;render();},BLUE,238);
    }
    int first=max(0,appPage-5),count=min(11,pages+1-first);
    if(pages)for(int i=0;i<count;i++){
        int x=240-(count-1)*12+i*24;block(x-5,677,10,10,5,WHITE,i+first==appPage?255:98);
        action(x-12,662,24,42,[j=i+first]{appPage=j;render();});
    }
}
void widgets(){
    heading("桌面小组件");
    const char*str[]={"听澜 · 本地音乐","电量与电压","内存与存储"};
    for(int i=0;i<3;i++){
        int y=197+i*157;block(22,y,436,120,34,i==widget?BLUE:WHITE,i==widget?177:37);
        icon(86,y+60,i==0?"sleeve":i==1?"charge":"files",68);label(146,y,234,120,str[i],24,WHITE,0);
        if(i==widget)icon(410,y+60,"check");
        action(22,y,436,120,[i]{widget=i;saveLayout();editing=false;home();});
    }
}
void widgetInfo(){
    if(!statline)return;
    if(widget==1){
        auto pack=battery::sample();int n=max(0,pack.percent);char b[90];
        snprintf(b,sizeof b,"%d%%     %.2f V",n,atof(read1(BAT+"voltage_now").c_str())/1e6);
        change(chargeText,pack.percent<0?"--":b);
        auto state=battery::state(pack);
        change(statline,state=="Full"?"电量已满":state=="Charging"?"正在充电":pack.reserve?"低电量省电":state=="Discharging"?"正在放电":"电池电量估算");
        width(statbar,n*263/100);
    }else{
        change(chargeText,memoryInfo());
        change(statline,mounted()?"TF 卡可用 "+to_string(freemb(TF))+" MB":"应用可用 "+to_string(freemb("/userdata"))+" MB");
    }
}
void customWidget(){
    icon(85,322,widget==1?"charge":"files",76);
    chargeText=label(151,274,280,46,"",23,WHITE,0);statline=label(151,317,280,35,"",18,SOFT,0);
    if(widget==1){block(151,358,263,6,3,WHITE,48);statbar=block(151,358,0,6,3,0x71ffd1);}
    action(22,263,436,118,[]{openPage(WIDGET);});widgetInfo();
}
void clearInactive(){
    int kept=0,closed=0;
    recent.erase(remove_if(recent.begin(),recent.end(),[&](const string&id){
        auto c=runtime::findApp(id);
        bool busy=(id=="@6"&&alarmAt)||(id=="@3"&&av::active&&!runtime::audible())||
            (id=="@2"&&av::recording)||(c&&(c->closing||!c->release||c->run||runtime::pinned(*c)));
        if(busy){++kept;return false;}
        if(c){journal::add("clean",id);runtime::close(id);}
        ++closed;return true;
    }),recent.end());
    render();
    runtime::hint("移除 "+to_string(closed)+" 张卡片    保留 "+to_string(kept)+" 张");
}
void tasks(){
    label(28,64,190,68,"多任务",33,WHITE,0);
    memlabel=label(186,72,266,55,memoryInfo(),19,SOFT,2);
    vector<string> cards;
    for(auto&id:recent)if(!appTitle(id).empty())cards.push_back(id);
    if(cards.empty())label(0,393,480,62,"暂无最近应用",24,SOFT);
    strip.init(root,156,588,98,cards.size(),0);
    strip.build=[cards](Obj row,int i){
        auto id=cards[i];string name=appTitle(id);
        frost(block(22,0,436,86,27,WHITE,style::opacity()/3,row));
        if(id=="@8")shop::mark(72,43,60,row);
        else if(id[0]=='@')icon(72,43,icons[id[1]-'0'],60,row);
        else if(id=="wifi")icon(72,43,"wifi",46,row);
        else{
            auto b=make_unique<Bitmap>();
            if(picture(string(APPS)+"/"+id+"/icon.png",*b,60,60)){
                b->d.header.cf=LV_COLOR_FORMAT_ARGB8888;imageAt(72,43,*b,0,row);rowImages[i].push_back(move(b));
            }
        }
        auto c=runtime::findApp(id);
        bool music=(id=="@3"&&!runtime::audible()&&av::active&&!av::recording&&!playingMovie)||runtime::owns(id);
        bool live=music||(id=="@6"&&alarmAt)||c;
        string state=music?(av::paused?"已暂停":"后台播放"):c?(c->closing?"退出中":!c->release?"兼容模式":c->run?"后台运行":"已保留"):live?"运行中":"最近打开";
        if(music){
            frost(block(261,17,52,52,26,WHITE,40,row));
            icon(287,43,av::paused?"play":"pause",34,row);
        }
        label(126,4,music?129:192,44,name,23,WHITE,0,row);label(126,45,music?130:192,33,state,17,live?0x6df2cb:SOFT,0,row);
        block(335,20,1,46,0,WHITE,50,row);
        frost(block(369,12,62,62,31,0xff647e,93,row));
        icon(400,43,"cancel",41,row);
    };
    strip.drop=[](int i){rowImages.erase(i);};
    strip.hit=[cards](int x,int y){
        // The initial contact chooses the action. Never reopen a task on
        // release jitter from the close target or the 28 px safety gap.
        int down=pressY-156+strip.position();
        if(x<0||y<0||down<0||(down+6)/98>=int(cards.size()))return;
        auto id=cards[(down+6)/98];
        bool music=runtime::owns(id)||(id=="@3"&&!runtime::audible()&&av::active&&!av::recording);
        if(pressX<350){
            if(pressX>=322||x>=322||pressX<22||down%98>=86||y/98!=down/98)return;
            if(music&&pressX>=249){navlog("task-pause");av::paused=!av::paused;render();return;}
            navlog("task-open");runApp(id);return;
        }
        navlog("task-close");
        journal::add("close",id);
        if(id=="@3"&&!runtime::audible()&&!av::recording)av::stop();
        if(id=="@6")alarmAt=0;
        if(runtime::findApp(id))runtime::close(id);
        recent.erase(remove(recent.begin(),recent.end(),id),recent.end());render();
    };
    strip.paint();
    pill(30,749,200,57,"返回桌面",home);
    pill(250,749,200,57,"清理闲置",clearInactive,BLUE,190);
}
void switcher(){
    if(page==INPUT){ime::close(false);return;}
    if(av::recording){av::stop();err=av::message();}
    if(playingMovie)runtime::releaseVideo();
    editing=false;openPage(TASKS);
}
