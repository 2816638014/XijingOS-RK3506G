namespace browser {
struct Item{string name;bool dir;long long size;int type;time_t modified;};
struct Location{string folder,filter;int position,fullPosition,sorting;};
vector<Location> parents;
int sortMode=0,unfilteredScroll=0;
string folded(string name){
    for(char&c:name)if(c>='A'&&c<='Z')c+='a'-'A';
    return name;
}
string modifiedText(time_t t){
    struct tm local{};char buf[32];
    if(!localtime_r(&t,&local)||!strftime(buf,sizeof buf,"%Y-%m-%d %H:%M",&local))return "";
    return buf;
}
vector<Item> entries;
string here=TF,selectedPath,clip,needle;
int scroll=0;pid_t worker=0;
bool cutting=false,ask=false,launched=false,limited=false,card=false;
int type(const string&name){
    auto ext=filesystem::path(name).extension().string();for(char&c:ext)c=tolower((unsigned char)c);
    if(ext==".png"||ext==".jpg"||ext==".jpeg")return PHOTO;
    if(ext==".wav"||ext==".flac"||ext==".aac"||ext==".ogg"||ext==".mp3"||ext==".m4a")return MUSIC;
    if(ext==".mp4"||ext==".avi"||ext==".m4v"||ext==".mkv"||ext==".mov"||ext==".h264")return VIDEO;
    if(ext==".gapp"&&here==string(TF)+"/Apps")return FILES;
    return -1;
}
bool managed(string n){
    return !strcasecmp(n.c_str(),"GlassCache")||!strcasecmp(n.c_str(),"GlassData")||!strcasecmp(n.c_str(),"GlassApps");
}
void refresh(){
    entries.clear();limited=false;
    card=mounted();
    if(!card){here=TF;clip.clear();parents.clear();needle.clear();scroll=0;return;}
    DIR*d=opendir(here.c_str());
    if(!d){here=TF;parents.clear();needle.clear();scroll=0;d=opendir(TF);if(!d)return;}
    string query=folded(needle);
    while(auto f=readdir(d)){
        string name=f->d_name;
        if(name[0]=='.'||name=="System Volume Information"||name=="$RECYCLE.BIN"||name=="LOST.DIR")continue;
        if(!query.empty()&&folded(name).find(query)==string::npos)continue;
        struct stat s{};
        if(lstat((here+"/"+name).c_str(),&s)||(!S_ISDIR(s.st_mode)&&!S_ISREG(s.st_mode)))continue;
        if(entries.size()>=1024){limited=true;break;}
        entries.push_back({name,bool(S_ISDIR(s.st_mode)),s.st_size,type(name),s.st_mtime});
    }
    closedir(d);
    sort(entries.begin(),entries.end(),[](const auto&a,const auto&b){
        if(a.dir!=b.dir)return a.dir>b.dir;
        if(sortMode==1&&a.modified!=b.modified)return a.modified>b.modified;
        if(sortMode==2&&!a.dir&&a.size!=b.size)return a.size>b.size;
        int cmp=strcasecmp(a.name.c_str(),b.name.c_str());
        return cmp?cmp<0:a.name<b.name;
    });
    if(qa)fprintf(stderr,"files level=%zu filtered=%d count=%zu sort=%d offset=%d\n",
        parents.size(),!needle.empty(),entries.size(),sortMode,scroll);
}
void list(){launched=false;ask=false;refresh();openPage(BROWSE);}
void start(){here=TF;scroll=unfilteredScroll=0;parents.clear();needle.clear();clip.clear();list();}
void back(){
    if(page==FILEOPS&&ask){ask=false;render();return;}
    if(page==FILEOPS||launched){list();return;}
    if(!needle.empty()){needle.clear();scroll=unfilteredScroll;}
    else if(!parents.empty()){
        auto prev=parents.back();parents.pop_back();
        here=prev.folder;needle=prev.filter;scroll=prev.position;unfilteredScroll=prev.fullPosition;sortMode=prev.sorting;
    }
    else{home();return;}
    list();
}
void work(string cmd,string from,string to){
    if(worker>0||!mounted()){runtime::hint("请检查 TF 卡或等待操作完成");return;}
    if(av::active&&av::path==from){runtime::hint("文件正在使用");return;}
    worker=fork();
    if(worker<0){runtime::hint("无法启动文件服务");return;}
    if(worker==0){
        execl("/usr/bin/python3","python3","-IB","/usr/bin/glass-files",cmd.c_str(),from.c_str(),to.c_str(),nullptr);
        _exit(2);
    }
    ask=false;openPage(BROWSE);
}
void tick(){
    if(worker<=0)return;int st=0;auto r=waitpid(worker,&st,WNOHANG);if(!r)return;
    worker=0;if(!st){clip.clear();needle.clear();}
    inbox::post("文件管理",st?"操作失败，请检查空间、权限或重名":"文件操作完成","files");
    if(page==BROWSE)list();
    if(!asleep)runtime::hint(st?"操作失败，请检查空间、权限或重名":"操作完成");
}
void prompt(int op){
    ime::origin=BROWSE;
    if(op==0){
        scroll=strip.position();
        if(needle.empty())unfilteredScroll=scroll;
        ime::request(needle.c_str(),0,[](const char*s){if(s){needle=s;scroll=needle.empty()?unfilteredScroll:0;list();}});
    }
    if(op==1)ime::request("",0,[](const char*s){if(s&&*s)work("mkdir",here,s);});
    if(op==2)ime::request(leaf(selectedPath).c_str(),0,[](const char*s){if(s&&*s)work("rename",selectedPath,s);});
}
void view(int j){
    auto item=entries[j];
    if(item.type<0){selectedPath=here+"/"+item.name;openPage(FILEOPS);return;}
    files.clear();indices.clear();int pos=0;
    for(auto &it:entries)if(!it.dir&&it.type==item.type){
        if(it.name==item.name)pos=files.size();
        indices.push_back(files.size());files.push_back({here+"/"+it.name,it.type,long((it.size+1023)/1024)});
    }
    kind=FILES;launched=true;selectFile(pos);
}
void draw(){
    heading("文件管理");
    if(card&&worker<=0)pill(374,64,86,52,"搜索",[]{prompt(0);});
    style::card(20,139,440,118,34);
    label(42,146,396,49,needle.empty()?("TF 卡"+here.substr(strlen(TF))):"搜索  "+needle,22,WHITE,0);
    label(42,196,382,42,!mounted()?"请插入存储卡":worker>0?"正在处理文件…":!clip.empty()?"待粘贴  "+leaf(clip):
        (limited?"仅列出前 1024 项":to_string(entries.size())+" 项")+"   ·   可用 "+to_string(freemb(TF))+" MiB",17,SOFT,0);
    if(entries.empty())label(20,430,440,54,!card?"未检测到 TF 卡":needle.empty()?"这里还没有文件":"此目录没有匹配的文件",21,SOFT);
    const char *modes[]={"名称","最新修改","最大文件"};
    if(card)for(int i=0;i<3;i++)
        pill(20+i*149,269,141,48,modes[i],[i]{
            if(worker>0||sortMode==i)return;
            scroll=unfilteredScroll=0;sortMode=i;list();
        },sortMode==i?BLUE:WHITE,sortMode==i?208:36);
    strip.init(root,331,390,83,entries.size(),scroll);
    strip.build=[](Obj row,int j){
        auto&e=entries[j];
        frost(block(20,0,440,76,23,WHITE,24,row));
        auto color=e.dir?0xfaaf49:e.type==MUSIC?0xed6e93:e.type==PHOTO?0x36bea6:BLUE;
        block(37,14,48,48,15,color,228,row);
        icon(61,38,icons[e.dir||e.type<0?FILES:e.type],35,row);
        label(101,3,283,41,e.name,20,WHITE,0,row);
        bool special=e.dir&&here==TF&&managed(e.name);
        string info=special?"由应用管理维护":e.dir?"文件夹":shop::sizeText(e.size);
        if(!special)info+="   "+modifiedText(e.modified);
        label(101,40,286,28,info,16,SOFT,0,row);
        label(391,0,62,76,e.dir?"›":"···",25,WHITE,1,row);
    };
    strip.hit=[](int x,int y){
        if(worker>0||x<20||x>460||y<0||y%83>=76||y/83>=int(entries.size()))return;
        if(!mounted()){start();return;}
        auto item=entries[y/83];scroll=strip.position();
        if(item.dir){
            if(here==TF&&managed(item.name)){shop::enter(1);return;}
            parents.push_back({here,needle,scroll,unfilteredScroll,sortMode});
            here+="/"+item.name;needle.clear();scroll=unfilteredScroll=0;list();
        }else if(x>=374||item.type<0){selectedPath=here+"/"+item.name;ask=false;openPage(FILEOPS);}
        else view(y/83);
    };
    strip.paint();
    if(worker>0||!mounted())return;
    pill(21,736,208,61,clip.empty()?"新建文件夹":"取消粘贴",[]{if(clip.empty())prompt(1);else{clip.clear();render();}});
    pill(247,736,210,61,clip.empty()?"应用与缓存":"粘贴到此处",[]{if(clip.empty())shop::enter(1);else work(cutting?"move":"copy",clip,here);},BLUE,223);
}
void options(){
    heading("文件详情");style::card(20,150,440,222,35);
    icon(240,212,"files",65);
    label(39,252,402,52,leaf(selectedPath),22);
    struct stat s{};lstat(selectedPath.c_str(),&s);
    label(40,306,400,38,shop::sizeText(s.st_size),18,SOFT);
    if(ask){
        label(15,452,450,60,"永久删除这个文件？",24);
        label(18,518,444,47,"此操作无法撤销",18,SOFT);
        pill(26,643,200,68,"取消",back);pill(246,643,207,68,"删除",[]{work("delete",selectedPath,"");},0xde5469,236);return;
    }
    for(int i=0;i<2;i++)pill(24+221*i,416,210,70,i?"移动":"复制",[i]{cutting=i;clip=selectedPath;list();});
    pill(24,508,431,68,"重命名",[]{prompt(2);});
    pill(24,600,431,68,"删除文件",[]{ask=true;render();},0xd74a65,174);
    label(25,697,430,58,"复制或移动后，到目标目录点粘贴",17,SOFT);
}
}
