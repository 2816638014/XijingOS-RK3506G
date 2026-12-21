namespace shop {
constexpr int green=0x77edc4,muted=0xbacbe2,red=0xff7285;
struct App {
    string id,name,local,version,desc,hash;
    long long body=0,download=0,cache=0,data=0,account=0;
    bool update=false;
    string iconPath()const{return local.empty()?"/run/glass-store/"+id+".png":string(APPS)+"/"+id+"/icon.png";}
};
vector<App> items;
string chosen,pending,op,info,connection;
int tab=0,scroll=0,stage=0,origin=HOME;
bool drop=false,bits[3]={true,false,false},card=false;
pid_t job=0;
string sizeText(long long n){
    if(n<1024)return to_string(n)+" B";
    char buf[48];double value=n/1024.;
    for(auto unit:{"KB","MB","GB","TB"}){
        if(value<1024||unit[0]=='T'){snprintf(buf,sizeof buf,"%.1f %s",value,unit);return buf;}
        value/=1024;
    }
    return "";
}
bool locked(const string&id){return job>0&&id==pending;}
void request(string cmd,string id="",string arg=""){
    if(job>0){runtime::hint("请等待当前操作完成");return;}
    if(!id.empty()&&runtime::findApp(id)){runtime::hint("请先关闭后台应用");return;}
    op=cmd;pending=id;info.clear();
    job=fork();
    if(!job){
        int fd=open("/run/glass-store.result",O_CREAT|O_TRUNC|O_WRONLY|O_NOFOLLOW,0600);
        if(fd<0)_exit(3);
        dup2(fd,1);close(fd);
        execl("/usr/bin/python3","python3","-IB","/usr/bin/glass-store",cmd.c_str(),id.c_str(),arg.c_str(),nullptr);_exit(2);
    }
    if(job<0){job=0;info="无法启动服务";}
}
void enter(int which,string id=""){
    origin=page;chosen=id;tab=which;scroll=stage=0;editing=false;card=mounted();
    if(!job)request(which==0?"refresh":"list");
    openPage(STORE);
}
void manage(string id){enter(1,id);}
void tick(){
    if(job<=0||(page==STORE&&strip.held))return;
    int status=0;auto result=waitpid(job,&status,WNOHANG);if(!result)return;
    job=0;
    string raw;
    ifstream f("/run/glass-store.result");raw.assign(istreambuf_iterator<char>(f),{});
    unlink("/run/glass-store.result");
    auto doc=(!status&&result>0)?cJSON_Parse(raw.c_str()):nullptr;
    auto field=[](cJSON*j,const char*k){return cJSON_GetObjectItemCaseSensitive(j,k);};
    auto str=[&](cJSON*j,const char*k)->string{auto q=field(j,k);return cJSON_IsString(q)?q->valuestring:"";};
    string ok=str(doc,"status");
    if(doc&&cJSON_IsArray(field(doc,"items"))){
        items.clear();card=cJSON_IsTrue(field(doc,"tf"));
        for(auto p=field(doc,"items")->child;p;p=p->next){
            auto n=[&](const char*k)->long long{auto x=field(p,k);return cJSON_IsNumber(x)?x->valuedouble:0;};
            App a{str(p,"id"),str(p,"name"),str(p,"local"),str(p,"version"),str(p,"description"),str(p,"sha")};
            a.update=cJSON_IsTrue(field(p,"update"));a.body=n("installed");a.cache=n("cache");a.data=n("data");a.account=n("account");a.download=n("size");
            if(!a.id.empty())items.push_back(move(a));
        }
    }
    cJSON_Delete(doc);
    if(ok=="offline"){connection="离线";info="连接失败，显示本机和上次目录";}
    else if(ok.empty()||ok=="failed")info="操作未完成，请检查网络、空间和应用状态";
    else if(ok=="source_error")info="未能验证软件源，请检查地址与网络";
    else if(op=="refresh"||op=="source"){connection=ok=="LAN"?"局域网":ok;info="已验证软件源";}
    else if(op=="install")info="安装完成";
    else if(op=="clear")info="已清理所选内容";
    else if(op=="remove"){
        recent.erase(remove(recent.begin(),recent.end(),pending),recent.end());
        info="已卸载";if(chosen==pending)chosen.clear();
    }
    if(op!="list"&&op!="refresh"&&!info.empty())inbox::post("应用商店",info,"files");
    pending.clear();stage=0;
    if(page==STORE)render();
    if(page!=STORE&&!info.empty()&&op!="refresh"&&op!="list"&&!asleep)runtime::hint(info);
}
string state(){
    if(job<=0)return info;
    return op=="install"?"正在下载并验证安装包…":op=="refresh"||op=="source"?"正在连接软件源…":op=="list"?"正在统计空间…":"正在处理，请稍候…";
}
void back(){
    if(stage){stage=stage==3?0:stage-1;render();return;}
    if(!chosen.empty()){chosen.clear();render();return;}
    home();
}
void mark(int x,int y,int w,Obj parent=nullptr){
    auto tile=frost(block(x-w/2,y-w/2,w,w,w/3,0x315ddb,255,parent));
    auto bag=frost(block(w/5,w*36/100,w*6/10,w*41/100,w/10,WHITE,245,tile));
    block(w/5,w/6,w/5,3,2,0x315ddb,255,bag);
    auto loop=block(w*35/100,w/5,w*30/100,w*34/100,w/5,WHITE,0,tile);
    lv_obj_set_style_border_width(loop,3,0);lv_obj_set_style_border_color(loop,lv_color_hex(WHITE),0);
}
void appRow(Obj row,int j,const App&a){
    frost(block(20,0,440,104,26,WHITE,25,row));
    auto b=make_unique<Bitmap>();
    if(picture(a.iconPath(),*b,64,64)){
        b->d.header.cf=LV_COLOR_FORMAT_ARGB8888;imageAt(69,52,*b,0,row);rowImages[j].push_back(move(b));
    }else mark(69,52,60,row);
    bool local=!a.local.empty();
    label(117,9,218,42,a.name,22,WHITE,0,row);
    label(117,51,226,35,local?"本体 "+sizeText(a.body)+"  缓存 "+sizeText(a.cache):a.version+"   ·   "+sizeText(a.download),15,muted,0,row);
    block(349,29,96,46,23,a.update?0x008c76:local?WHITE:BLUE,local&&!a.update?33:226,row);
    label(349,29,96,46,a.update?"可更新":local?"管理":"获取",18,WHITE,1,row);
}
void row(int y,string title,string note,bool on){
    frost(block(22,y,436,92,26,WHITE,on?43:21));
    label(42,y+6,311,42,title,22,WHITE,0);
    label(42,y+47,335,33,note,17,muted,0);
    block(376,y+30,60,33,17,on?BLUE:0x506079);
    block(on?405:380,y+34,25,25,13,WHITE);
}
void confirm(const App&a){
    heading(stage==2?"再次确认":drop?"卸载应用":"清理空间");
    label(28,144,426,54,a.name,29,WHITE,0);
    label(28,198,426,42,drop?"将移除本体，勾选额外删除的内容":"只删除已勾选的内容",19,muted,0);
    string names[]={"缓存","日常数据","账号与登录"};
    string notes[]={"可重新生成","阅读进度、设置等","本机授权，需要重新登录"};
    long long n[]={a.cache,a.data,a.account};
    for(int i=0;i<3;i++){
        int y=264+i*107;
        row(y,names[i]+"   "+sizeText(n[i]),notes[i],bits[i]);
        if(stage==1)action(22,y,436,92,[i]{bits[i]=!bits[i];render();});
    }
    label(18,594,444,45,stage==2?"删除后无法恢复，确认所选范围":card?"未选中的内容会保留":"TF 卡未挂载，仅处理机内数据",19,stage==2?red:muted);
    pill(24,705,154,68,"取消",[]{stage=0;render();});
    pill(192,705,264,68,stage==2?"确认永久删除":drop?"卸载":bits[1]||bits[2]?"继续":"清除缓存",[]{
        if(!drop&&!bits[0]&&!bits[1]&&!bits[2]){runtime::hint("请先选择内容");return;}
        if((bits[1]||bits[2])&&stage==1){stage=2;render();return;}
        string flags;for(bool b:bits)flags+=b?'1':'0';flags+=card?'1':'0';
        request(drop?"remove":"clear",chosen,flags);stage=0;render();
    },drop||bits[1]||bits[2]?0xe6536b:BLUE,230);
}
void detail(const App&a){
    if(stage){confirm(a);return;}
    bool local=!a.local.empty();
    heading("应用详情");
    style::card(20,140,440,202,36);
    if(!thumb(a.iconPath(),85,206,80,80))mark(85,206,80);
    label(145,157,290,49,a.name,26,WHITE,0);
    label(145,209,290,32,local?(a.update?a.local+"  →  "+a.version:"已安装  "+a.local):"版本  "+a.version,18,muted,0);
    auto desc=label(43,258,394,26,a.desc.empty()?"此应用来自本地安装包":a.desc,18,SOFT,0);
    lv_label_set_long_mode(desc,LV_LABEL_LONG_WRAP);lv_obj_set_height(desc,76);
    style::card(20,357,440,244,32);
    int i=0;
    auto line=[&](string key,string value,int color=WHITE){
        int y=370+i++*43;label(44,y,222,44,key,19,SOFT,0);label(244,y,188,44,value,19,color,2);
    };
    line(local?"应用本体":"安装包下载",sizeText(local?a.body:a.download));
    line("缓存",sizeText(a.cache),green);line("日常数据",sizeText(a.data));line("账号与登录",sizeText(a.account));
    line(local?"本体 + 缓存":"来源",local?sizeText(a.body+a.cache):"已签名目录");
    bool live=runtime::findApp(a.id);
    label(14,611,452,44,job>0?state():live?"正在运行，管理前请关闭应用":!info.empty()?info:"应用拥有系统权限，仅安装可信来源",17,SOFT);
    if(job>0)return;
    auto install=[a]{request("install",a.id,a.hash);render();};
    if(!local){
        if(a.cache||a.data||a.account){
            pill(22,683,226,70,"安装  "+sizeText(a.download),install,BLUE,242);
            pill(260,683,198,70,"清理保留项",[]{drop=false;stage=1;bits[0]=true;bits[1]=bits[2]=false;render();});
        }else pill(37,683,406,72,"确认安装   "+sizeText(a.download),install,BLUE,242);
        return;
    }
    pill(22,666,208,64,"打开",[a]{runApp(a.id);},BLUE,235);
    if(live){pill(244,666,214,64,"关闭应用",[a]{journal::add("manage",a.id);runtime::close(a.id);render();});return;}
    if(a.update)pill(244,666,214,64,"更新  "+sizeText(a.download),install,0x108976,235);
    else pill(244,666,214,64,"检查更新",[]{request("refresh");render();});
    for(int j=0;j<2;j++)pill(22+j*222,747,208,57,j?"卸载":"清理空间",[j]{
        drop=j;stage=1;bits[0]=true;bits[1]=bits[2]=false;render();
    },j?0xe95973:WHITE,j?123:36);
}
void draw(){
    if(stage==3){
        heading("软件源");
        string current=read1("/userdata/.glass-store-url");
        if(current.empty())current=read1("/usr/lib/glass/sources.txt");
        style::card(20,147,440,162,32);
        label(42,160,388,45,"首选地址",23,WHITE,0);
        auto url=label(42,217,387,27,current,18,SOFT,0);
        lv_label_set_long_mode(url,LV_LABEL_LONG_WRAP);lv_obj_set_height(url,78);
        label(26,340,425,48,"可输入局域网 IP 和端口或 HTTPS 网址",20);
        label(26,394,425,48,"新地址验签通过后才会保存",18,SOFT);
        label(26,435,425,48,"备用通道   ·   USB 调试转发",18,SOFT);
        pill(30,550,420,68,"修改地址",[current]{
            ime::origin=STORE;
            ime::request(current.c_str(),0,[](const char*s){
                if(s&&*s){stage=0;request("source","",s);render();}
            });
        },BLUE,240);
        pill(30,642,420,68,"恢复默认地址",[]{stage=0;request("source");render();});
        return;
    }
    if(!chosen.empty()){
        for(auto&a:items)if(a.id==chosen){detail(a);return;}
        heading("应用管理");label(18,333,444,60,job>0?state():"未找到应用",21);return;
    }
    heading("应用商店");
    pill(371,64,88,52,"刷新",[]{if(!job){if(strip.active())scroll=strip.position();request("refresh");render();}});
    int installed=0,updates=0;vector<int> shown;
    for(int i=0;i<(int)items.size();i++){
        auto&a=items[i];installed+=!a.local.empty();updates+=a.update;
        if(tab==0?!a.version.empty():tab==1?!a.local.empty():a.update)shown.push_back(i);
    }
    frost(block(20,140,440,118,34,0x3657a2,184));
    pill(341,156,102,49,"软件源",[]{if(job<=0){scroll=strip.position();stage=3;render();}});
    label(42,151,392,47,"应用可用  "+to_string(freemb("/userdata"))+" MiB",26,WHITE,0);
    label(42,201,396,36,job>0||!info.empty()?state():"已安装 "+to_string(installed)+" 个    ·    "+(mounted()?"TF 卡缓存":"机内缓存"),18,SOFT,0);
    string tabs[]={"发现","已安装","更新 "+to_string(updates)};
    for(int j=0;j<3;j++){
        int x=20+148*j;
        if(tab==j)block(x,277,140,48,24,WHITE,45);
        label(x,277,140,48,tabs[j],21,tab==j?WHITE:SOFT);
        action(x,268,140,66,[j]{tab=j;scroll=0;render();});
    }
    if(shown.empty())label(24,447,432,70,job>0?"正在加载…":tab==2?"暂时没有可用更新":tab==0?"暂无目录，请检查电脑端服务":"暂无已安装应用",21);
    strip.init(root,348,419,116,shown.size(),scroll);
    strip.build=[shown](Obj row,int j){appRow(row,j,items[shown[j]]);};
    strip.drop=[](int i){rowImages.erase(i);};
    strip.hit=[shown](int x,int y){
        if(job>0||x<20||x>460||y<0||y%116>=104||y/116>=int(shown.size()))return;
        scroll=strip.position();chosen=items[shown[y/116]].id;info.clear();render();
    };
    strip.paint();
    label(20,775,440,39,(connection.empty()?"本机":connection)+"    ·    "+(card?"缓存优先存入 TF 卡":"仅显示机内空间"),16,muted);
}
}
