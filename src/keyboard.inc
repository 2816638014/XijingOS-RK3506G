namespace ime{
int origin=APP;
string value,compose,tip;bool chinese,shift,symbols,secure,reveal,requested,adding;int first;
void(*callback)(const char*);
wifi::Access ap;
vector<string> chars(string s){
    vector<string> v;
    for(size_t i=0;i<s.size();){size_t j=i+1;while(j<s.size()&&(s[j]&0xc0)==0x80)j++;v.push_back(s.substr(i,j-i));i=j;}
    return v;
}
int cursor=0;
void reset(){cursor=0;adding=false;compose.clear();first=0;shift=symbols=chinese=reveal=false;tip.clear();}
void request(const char*s,int secret,void(*done)(const char*)){
    if(!done||requested||callback)return;
    reset();callback=done;value=s?s:"";cursor=chars(value).size();secure=secret;requested=true;
}
void close(bool accept){
    if(adding&&accept){
        if(value.empty()||value.size()>32){tip="网络名称应为 1–32 字节";render();return;}
        ap={value,"",0,0,1};reset();secure=true;value.clear();render();return;
    }
    if(callback){
        auto cb=callback;callback=nullptr;int to=origin;origin=APP;openPage(to);cb(accept?value.c_str():nullptr);
    }else{
        if(accept&&!wifi::join(ap,value)){tip=wifi::report;render();return;}
        openPage(NET);
    }
    fill(value.begin(),value.end(),'\0');value.clear();compose.clear();
}
struct Choice {string text;size_t used;};
vector<Choice> candidates(){
    vector<Choice> out;
    if(compose.empty())return out;
    static map<string,string> charsByKey;
    if(charsByKey.empty()){ifstream in(string(SHARE)+"pinyin.txt");string k,s;while(in>>k>>s)charsByKey[k]=s;}
    static string prefix,bucket;
    if(compose.size()>=2&&prefix!=compose.substr(0,2)){
        prefix=compose.substr(0,2);bucket.clear();
        int idx=(prefix[0]-'a')*26+prefix[1]-'a';
        ifstream f(string(SHARE)+"phrases.bin",ios::binary);
        char magic[4];uint32_t bounds[2];
        if(f.read(magic,4)&&!memcmp(magic,"GPY1",4)&&f.seekg(4+idx*4)&&
           f.read((char*)bounds,8)&&bounds[1]>bounds[0]&&bounds[1]-bounds[0]<=65536){
            bucket.resize(bounds[1]-bounds[0]);
            if(!f.seekg(bounds[0])||!f.read(bucket.data(),bucket.size()))bucket.clear();
        }
    }
    // Consume the longest full word first, keeping uncommitted syllables.
    for(size_t n=compose.size();n>=2;--n){
        auto key=compose.substr(0,n)+" ";
        auto pos=bucket.find(key);
        while(pos!=string::npos&&pos&&bucket[pos-1]!='\n')pos=bucket.find(key,pos+1);
        if(pos==string::npos)continue;
        pos+=key.size();
        while(pos<bucket.size()){
            size_t end=bucket.find_first_of(" \n",pos);if(end==string::npos)break;
            out.push_back({bucket.substr(pos,end-pos),n});
            if(bucket[end]=='\n')break;
            pos=end+1;
        }
    }
    for(size_t n=min<size_t>(compose.size(),6);n;--n){
        auto it=charsByKey.find(compose.substr(0,n));if(it==charsByKey.end())continue;
        for(auto&s:chars(it->second))out.push_back({s,n});
        break;
    }
    return out;
}
size_t byteAt(int pos){
    size_t i=0;while(pos-->0&&i<value.size()){
        ++i;while(i<value.size()&&(value[i]&0xc0)==0x80)++i;
    }
    return i;
}
void insert(const string&s,size_t used=0){
    if(value.size()+s.size()>256){tip="输入内容过长";render();return;}
    value.insert(byteAt(cursor),s);cursor+=chars(s).size();compose.erase(0,used);
    first=0;tip.clear();render();
}
void key(string k){
    int choice=first;first=0;tip.clear();
    if(k=="退格"){
        if(!compose.empty())compose.pop_back();
        else if(cursor>0){auto end=byteAt(cursor);--cursor;auto begin=byteAt(cursor);value.erase(begin,end-begin);}
    }else if(k=="中 / 英"){chinese=!chinese;symbols=shift=false;compose.clear();}
    else if(k=="#+="||k=="ABC"){symbols=!symbols;compose.clear();}
    else if(k=="大写"||k=="小写"){chinese=false;compose.clear();shift=!shift;}
    else if(k=="完成"){if(!compose.empty())tip="请先选择候选词";else{close(true);return;}}
    else if(k=="空格"){
        if(compose.empty()){insert(" ");return;}
        auto c=candidates();
        if(c.empty()){insert(compose,compose.size());return;}
        auto &pick=c[choice<int(c.size())?choice:0];
        insert(pick.text,pick.used);return;
    }else if(chinese&&!symbols&&k.size()==1&&k[0]>='a'&&k[0]<='z'){
        if(compose.size()<24)compose+=k;else tip="请先选择候选词";
    }else if(!compose.empty())tip="请先选择候选词";
    else {insert(k);return;}
    render();
}
void button(int x,int y,int w,string k,bool accent=false){
    block(x+2,y,w-4,57,11,accent?BLUE:WHITE,accent?235:44);label(x,y,w,57,k,k.size()>1?18:24);
    action(x,y-3,w,64,[k]{key(k);});
}
void draw(){
    heading(adding?"添加 Wi-Fi":callback?(origin==STORE?"修改软件源":"输入"):ap.id.empty()&&ap.security?"无线密码":"确认连接");
    label(29,141,422,59,adding?"网络名称  ·  WPA / WPA2":callback?(chinese?"简体拼音":"英文键盘"):ap.name,26,WHITE,0);
    auto arr=chars(value);string shown;
    cursor=clamp(cursor,0,(int)arr.size());
    int visible=secure?12:15;
    int left=max(0,cursor-visible+2);left=min(left,max(0,(int)arr.size()-visible));
    for(int i=left;i<=min((int)arr.size(),left+visible);i++){
        if(i==cursor)shown+="|";
        if(i<(int)arr.size()&&i<left+visible)shown+=secure&&!reveal?"•":arr[i];
    }
    block(22,224,436,78,24,WHITE,34);
    label(42,224,secure?317:396,78,value.empty()?"请输入内容":shown,23,value.empty()?SOFT:WHITE,0);
    if(secure){label(369,225,82,76,reveal?"隐藏":"显示",18);action(367,218,91,89,[]{reveal=!reveal;render();});}
    if(compose.empty()){
        label(70,311,340,54,tip.empty()?(chinese?"拼音  ·  空格选词":"English  ·  QWERTY"):tip,19,SOFT,1);
        for(int i=0;i<2;i++){
            icon(i?429:51,338,i?"arrow":"back",27);
            action(i?392:14,307,74,60,[i]{cursor+=i?1:-1;render();});
        }
    }else label(24,316,432,46,tip.empty()?compose:tip,20,SOFT,0);
    auto cand=candidates();
    if(!cand.empty()){
        int count=cand.front().text.size()>6?3:cand.front().text.size()>3?4:7;
        int w=364/count;
        for(int i=0;i<count&&first+i<(int)cand.size();++i){
            auto c=cand[first+i];
            if(!i)block(6,375,w-4,57,17,BLUE,96);
            label(4+i*w,374,w,63,c.text,count==3?21:24);
            action(4+i*w,369,w,72,[c]{insert(c.text,c.used);});
        }
        icon(391,405,"back",32);icon(447,405,"arrow",32);
        action(366,370,52,70,[count]{first=max(first-count,0);render();});
        action(419,370,61,70,[count,n=(int)cand.size()]{if(first+count<n)first+=count;render();});
    }else if(!compose.empty())label(0,374,480,63,"空格输入原拼音",19,SOFT);
    const string rows[]={"1234567890",symbols?"!@#$%^&*()":"qwertyuiop",symbols?"-_=+[]{}\\|":"asdfghjkl",symbols?";:'\",.<>?":"zxcvbnm"};
    for(int j=0;j<4;j++){
        int n=rows[j].size(),w=j==3?(symbols?45:48):47,x=(480-w*n)/2,y=456+67*j;
        if(j==3){if(symbols)x=5;else button(4,y,65,shift?"小写":"大写",shift);}
        for(int i=0;i<n;i++){char c=rows[j][i];if(shift&&!chinese)c=toupper(c);button(x+w*i,y,w,string(1,c));}
        if(j==3)button(411,y,65,"退格");
    }
    if(symbols){button(4,375,90,"/");button(99,375,90,"`");button(194,375,90,"~");}
    button(4,724,86,"中 / 英",chinese);button(90,724,72,symbols?"ABC":"#+=");
    button(162,724,144,"空格");button(306,724,52,symbols?"~":".");button(358,724,118,"完成",true);
}
}
int wifiScroll;
wifi::Access pendingAP;
void networks(){
    heading("无线网络");
    bool on=online();
    block(387,73,64,36,18,on?BLUE:0x56657a);
    block(on?419:391,77,28,28,14,WHITE);
    action(364,56,104,70,[]{toggle();render();});
    if(on)ssid=wifi::current();
    frost(block(20,141,440,116,33,on?0x2b64c2:0x536078,186));
    block(40,166,66,66,24,WHITE,34);icon(73,199,on?"wifi":"nowifi",42);
    label(125,151,312,52,wireless>0?"切换中…":!on?"Wi-Fi 已关闭":ssid.empty()?"未连接":ssid,24,WHITE,0);
    label(125,202,315,37,on?wifi::linkInfo():"轻触开启 Wi-Fi",18,SOFT,0);
    action(20,141,440,116,[]{if(!online())toggle();else wifi::scan();render();});
    style::card(20,272,440,78,27);
    label(41,272,154,78,"无线省电",21,WHITE,0);
    label(184,272,218,78,wifi::keepAwake?"保持唤醒":wifi::disconnectIdle?"息屏空闲 30 秒断网":"省电并保持连接",18,SOFT,2);
    icon(429,310,"arrow",21);
    action(20,272,440,78,[]{
        if(wifi::keepAwake){wifi::keepAwake=false;wifi::disconnectIdle=true;}
        else if(wifi::disconnectIdle)wifi::disconnectIdle=false;
        else wifi::keepAwake=true;
        write1("/userdata/.glass-wifi-awake",wifi::keepAwake?"1":"0");
        write1("/userdata/.glass-wifi-standby",wifi::disconnectIdle?"off":"keep");render();
    });
    if(!on)return;
    label(31,358,420,56,wifi::report,19,SOFT,0);
    int n=wifi::list.size();
    strip.init(root,417,307,85,n,wifiScroll);
    strip.build=[](Obj row,int i){
        if(i>=int(wifi::list.size()))return;
        auto&a=wifi::list[i];bool connected=a.name==ssid;
        frost(block(20,0,440,77,24,WHITE,connected?41:23,row));
        label(42,4,309,39,a.name,20,WHITE,0,row);
        string sec=connected?"已连接":!a.id.empty()?"已保存":a.security==1?"加密":a.security==0?"开放网络":"其他认证";
        label(42,39,336,31,sec+(a.freq>4000?"   ·   5 GHz":"   ·   2.4 GHz")+"   ·   "+to_string(a.db)+" dBm",16,connected?0x83f6c6:SOFT,0,row);
        int bars=a.db>=-58?4:a.db>=-69?3:a.db>=-78?2:1;
        for(int j=0;j<4;j++)block(390+j*11,43-j*6,7,10+j*6,3,connected?0x83f6c6:WHITE,j<bars?242:55,row);
    };
    strip.hit=[](int x,int y){
        if(x<20||x>460||y<0||y%85>=77||y/85>=int(wifi::list.size())||wifi::busy())return;
        wifiScroll=strip.position();auto a=wifi::list[y/85];
        if(a.name==ssid){wifi::report="当前网络   ·   "+wifi::linkInfo();render();return;}
        if(a.security==2&&a.id.empty()){wifi::report="不支持此认证方式";render();return;}
        pendingAP=a;
        if(a.id.empty()&&a.security){ime::reset();ime::ap=a;ime::value.clear();ime::secure=true;openPage(INPUT);}
        else openPage(CONFIRM_NET);
    };
    strip.paint();
    pill(21,742,209,60,"添加网络",[]{if(!wifi::busy()){ime::reset();ime::secure=false;ime::value.clear();ime::adding=true;openPage(INPUT);}});
    pill(246,742,212,60,wifi::busy()?"取消连接":"重新扫描",[]{if(wifi::busy())wifi::cancel();else wifi::scan();render();},BLUE,225);
}
void connectPage(){
    heading("连接网络");icon(240,248,"wifi",85);
    label(22,326,436,78,pendingAP.name,28);
    label(22,421,436,50,pendingAP.id.empty()?"此网络开放，通信可能不安全":"使用已保存的网络配置",20,SOFT);
    pill(96,549,288,74,"连接",[]{wifi::join(pendingAP,"");openPage(NET);},BLUE,239);
    pill(96,650,288,74,"取消",[]{openPage(NET);});
}
