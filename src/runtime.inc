#include "../apps/bili/lib/cJSON.h"
extern bool asleep,remote,overlay;
extern int landscape;
extern int64_t hideAt;
extern string pendingURL,remoteTitle;
int requestPlay(const char*,const char*);
int requestBili(const char*,const char*,const char*);
void remember(string);
namespace runtime {
struct Client {
    string id,dir,assets,data,cache,account;
    glass_host host{};
    void *lib=nullptr;
    void (*state)(int)=nullptr;
    int (*release)()=nullptr;
    int (*back)()=nullptr;
    void (*reopen)()=nullptr;
    int (*game)()=nullptr;
    void (*contacts)(const glass_point*,unsigned)=nullptr;
    bool keep=false,run=false,play=false,screen=false,closing=false,started=false;
    int last=0;
    int64_t used=0;
};
// Only the owners move on growth. Each published glass_host address stays stable.
vector<unique_ptr<Client>> slots;
constexpr int reserveKB=14*1024;
void bindHost(Client&c,bool enabled);
string owner,requestedExit;
Obj parking=nullptr;
int freeKB(){
    ifstream f("/proc/meminfo");string s,u;int n;
    while(f>>s>>n>>u)if(s=="MemAvailable:")return n;
    return 0;
}
Client* findApp(const string&id){
    for(auto&c:slots)if(c&&c->id==id)return c.get();return nullptr;
}
bool owns(const string&id){return !owner.empty()&&owner==id&&av::active;}
bool audible(){return !owner.empty()&&av::active;}
bool allowScreen(){
    auto c=findApp(owner);return c&&c->screen&&av::active;
}
void stop(){
    av::stop();owner.clear();dm::clear();remote=false;playingMovie=false;
}
void releaseVideo(){
    auto c=findApp(owner);
    if(remote&&c&&c->play&&av::active){
        av::audioOnly=true;playingMovie=remote=false;
        navlog("background-audio");
    }else if(playingMovie)stop();
}
void resume(){
    if(!audible())return;
    appdir=string(APPS)+"/"+owner;appname=read1(appdir+"/name");
    remember(owner);playingMovie=remote=true;overlay=true;landscape=0;
    frame=Bitmap{};av::audioOnly=false;av::paused=false;hideAt=nowms()+2500;
    navlog("resume-video");openPage(PLAY);
}
bool present(Client&c){return page==APP&&appdir==c.dir;}
bool pinned(Client&c){
    return (appdir==c.dir&&(page==APP||page==INPUT||((page==PANEL||page==INBOX)&&(under==APP||under==INPUT))))||owns(c.id)||(remote&&c.id==owner);
}
void notify(Client&c){
    int state=(asleep||guard::sheet)?(c.screen?GLASS_SCREEN_OFF:GLASS_SUSPENDED):
        present(c)?GLASS_FOREGROUND:c.run?GLASS_BACKGROUND:GLASS_RETAINED;
    if(state==c.last||c.closing)return;
    if(c.last==GLASS_FOREGROUND)indicator::release();
    c.last=state;bindHost(c,state==GLASS_FOREGROUND);
    if(c.started&&c.state)c.state(state);
    if(qa)fprintf(stderr,"lifecycle %s state=%d\n",c.id.c_str(),state);
}
void detach(){
    if(!appBody)return;
    if(!parking)parking=lv_obj_create(nullptr);
    lv_obj_add_flag(appBody,LV_OBJ_FLAG_HIDDEN);lv_obj_set_parent(appBody,parking);
    appBody=nullptr;appBack=nullptr;reopenApp=nullptr;
}
bool unload(unique_ptr<Client>&slot){
    auto&c=*slot;
    if(c.started&&(!c.release||!c.release()))return false;
    lv_obj_delete(c.host.root);
    if(c.lib)dlclose(c.lib);
    if(qa)fprintf(stderr,"released %s\n",c.id.c_str());
    slot.reset();malloc_trim(0);return true;
}
void close(string id){
    if(owns(id))stop();
    for(auto&c:slots)if(c&&c->id==id){
        if(c->started&&!c->release){journal::add("legacy",id);restartHome=quit=true;return;}
        c->closing=true;if(!pinned(*c))unload(c);return;
    }
}
void hint(string s){
    auto b=frost(block(28,670,424,70,26,INK,226,lv_layer_top()));
    label(4,0,416,70,s,19,WHITE,1,b);lv_obj_delete_delayed(b,2150);
}
bool reclaim(){
    unique_ptr<Client>*candidate=nullptr;
    for(auto&c:slots)if(c&&!c->closing&&c->release&&!pinned(*c)&&(!candidate||c->used<(*candidate)->used))candidate=&c;
    if(!candidate)return false;
    if(qa)fprintf(stderr,"pressure victim=%s available=%d\n",(*candidate)->id.c_str(),freeKB());
    journal::add(qa?"test-pressure":"pressure",(*candidate)->id,freeKB());
    (*candidate)->closing=true;
    return unload(*candidate);
}
void tick(int64_t t){
    if(!requestedExit.empty()){
        auto id=requestedExit;requestedExit.clear();
        journal::add("exit",id);
        auto c=findApp(id);
        if(c&&present(*c))home();
        close(id);
    }
    if(!owner.empty()&&!av::active&&!remote){owner.clear();av::audioOnly=false;dm::clear();if(page==HOME||page==PANEL||page==TASKS)render();}
    static int64_t due=0;if(t<due)return;due=t+250;
    bool redraw=false;
    for(auto&c:slots)if(c){
        if(!c->closing&&!c->keep&&c->release&&!pinned(*c)){
            journal::add("auto",c->id);c->closing=true;
        }
        if(c->closing&&!pinned(*c)){redraw|=unload(c);continue;}
        notify(*c);
    }
    static int64_t check=0;
    if(t>check){
        check=t+2500;int kb=freeKB();
        if(kb>0&&kb<20480&&!slideActive()){cacheSlides(false);kb=freeKB();}
        if(qa&&unlink("/run/glass.qa-pressure")==0)kb=reserveKB-1;
        if(kb>0&&kb<reserveKB)redraw|=reclaim();
    }
    if(redraw&&(page==TASKS||page==STORE))render();
}
void policy(Client&c){
    ifstream f(c.dir+"/app.json");
    string s(16384,'\0');f.read(s.data(),s.size());s.resize(f.gcount());
    auto json=cJSON_Parse(s.c_str());
    auto bg=cJSON_GetObjectItemCaseSensitive(json,"background");
    auto yes=[&](const char*k){return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(bg,k));};
    c.keep=c.release&&c.state&&yes("keep_alive");c.play=c.keep&&yes("playback");
    c.screen=c.keep&&yes("screen_off");c.run=c.keep&&yes("run");cJSON_Delete(json);
}
// ABI 1 callbacks have no context argument. Dispatch through the currently
// visible host and replace every inactive host's actions with inert stubs.
Client* front(){
    if(page!=APP||asleep||guard::sheet)return nullptr;
    for(auto&c:slots)if(c&&!c->closing&&present(*c))return c.get();
    return nullptr;
}
int gameMode(){
    auto c=front();
    if(!c||!c->started||!c->game)return 0;
    int mode=c->game();
    return mode==2&&c->contacts?2:mode==1?1:0;
}
void bindHost(Client&c,bool enabled){
    if(!enabled){
        c.host.rgb=[](uint32_t){return -1;};
        c.host.exit_app=[]{};
        c.host.input=[](const char*,int,void(*)(const char*)){};
        c.host.play_https=[](const char*,const char*){return -1;};
        c.host.play_bili=[](const char*,const char*,const char*){return -1;};
        return;
    }
    c.host={sizeof(glass_host),GLASS_ABI,c.host.root,font,
        []{if(auto active=front())requestedExit=active->id;},c.assets.c_str(),c.data.c_str(),
        [](const char*s,int secret,void(*cb)(const char*)){if(front())ime::request(s,secret,cb);},
        [](const char*u,const char*t){return front()?requestPlay(u,t):-1;},
        [](const char*u,const char*t,const char*i){return front()?requestBili(u,t,i):-1;},c.cache.c_str(),c.account.c_str(),
        [](uint32_t rgb){return front()?indicator::color(rgb):-1;}};
}
bool room(const string&id){
    if(auto c=findApp(id)){if(!c->closing)return true;hint("应用正在退出，请稍后重试");return false;}
    int kb=freeKB();
    if(kb>0&&kb<20480&&!slideActive()){cacheSlides(false);kb=freeKB();}
    while(kb>0&&kb<reserveKB){
        if(!reclaim()){hint("可用内存不足，请先关闭应用");return false;}
        kb=freeKB();
    }
    return true;
}
void show(){
    string id=leaf(appdir);Client*c=findApp(id);
    if(!c){
        size_t i=0;while(i<slots.size()&&slots[i])++i;
        if(i==slots.size())slots.emplace_back();
        if(qa)fprintf(stderr,"load %s index=%zu available=%d\n",id.c_str(),i,freeKB());
        slots[i]=make_unique<Client>();c=slots[i].get();
        c->id=id;c->dir=appdir;c->assets=appdir+"/assets";
        auto dirFor=[&](string base,string sub){
            struct stat a{},b{};
            const string fail="/dev/null";
            if(lstat(base.c_str(),&a)||!S_ISDIR(a.st_mode)||stat("/",&b)||a.st_dev==b.st_dev)return fail;
            for(auto&part:{sub,id}){
                base+="/"+part;mkdir(base.c_str(),0700);
                if(lstat(base.c_str(),&b)||!S_ISDIR(b.st_mode)||b.st_dev!=a.st_dev||access(base.c_str(),W_OK))return fail;
            }
            return base;
        };
        c->account=dirFor("/userdata",".glass-accounts");
        c->cache=dirFor(TF,"GlassCache");
        c->data=dirFor(TF,"GlassData");
        if(c->cache=="/dev/null")c->cache=dirFor("/oem","GlassCache");
        if(c->data=="/dev/null")c->data=dirFor("/oem","cache"); // preserve old offline data
        c->host.root=block(0,122,480,680,0,0,0);
        bindHost(*c,true);
        if((c->lib=dlopen((appdir+"/app.so").c_str(),RTLD_NOW|RTLD_LOCAL))){
            c->state=(void(*)(int))dlsym(c->lib,"glass_state_v1");
            c->release=(int(*)())dlsym(c->lib,"glass_release_v1");
            c->back=(int(*)())dlsym(c->lib,"glass_back_v1");
            c->game=(int(*)())dlsym(c->lib,"glass_game_v1");
            c->contacts=(void(*)(const glass_point*,unsigned))dlsym(c->lib,"glass_contacts_v1");
            c->reopen=(void(*)())dlsym(c->lib,"glass_reopen_v1");
            policy(*c);
            auto entry=(int(*)(const glass_host*))dlsym(c->lib,"glass_app_v1");
            c->started=entry&&entry(&c->host)==0;
        }
        if(!c->started){
            journal::add("failed",id);
            c->back=nullptr;c->reopen=nullptr;
            label(0,230,480,65,"应用加载失败",23,WHITE,1,c->host.root);
        }else journal::add("open",id);
    }else{
        lv_obj_set_parent(c->host.root,root);lv_obj_remove_flag(c->host.root,LV_OBJ_FLAG_HIDDEN);
    }
    appBody=c->host.root;appBack=c->back;reopenApp=c->reopen;c->used=nowms();notify(*c);
}
}
