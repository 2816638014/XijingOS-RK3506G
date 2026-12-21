#include "glass.h"
#include "glass_scroll.hpp"
#include <fstream>
#include <turbojpeg.h>
#include "cJSON.h"
#include "qrcodegen.h"
#include <curl/curl.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <string>
#include <cstring>
#include <cstdio>
#include <vector>
#include <thread>
#include <unistd.h>
#include <sys/stat.h>
using namespace std;
namespace {
using Obj=lv_obj_t*;
using J=cJSON*;
using Doc=unique_ptr<cJSON,decltype(&cJSON_Delete)>;
const glass_host* H;
constexpr auto jar="/userdata/.glass-bili/session";
constexpr auto tmp="/userdata/.glass-bili/session.new";
const string api="https://api.bilibili.com/x/",passport="https://passport.bilibili.com/x/passport-login/web/qrcode/";
J field(J j,const char*k){return cJSON_GetObjectItemCaseSensitive(j,k);}
string str(J j,const char*k){auto s=cJSON_GetStringValue(field(j,k));return s?s:"";}
int number(J j,const char*k){auto p=field(j,k);return cJSON_IsNumber(p)?p->valueint:-999;}
size_t collect(char*p,size_t a,size_t b,void*v){
 auto&s=*(string*)v;if(s.size()+a*b>1400000)return 0;s.append(p,a*b);return a*b;
}
Doc get(const string&url,bool login=false){
 auto c=curl_easy_init();if(!c)throw string("网络初始化失败");
 string s;curl_easy_setopt(c,CURLOPT_URL,url.c_str());
 curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(c,CURLOPT_TIMEOUT,10L);
 curl_easy_setopt(c,CURLOPT_CAINFO,"/usr/share/glass/web-ca.pem");
 curl_easy_setopt(c,CURLOPT_REFERER,"https://www.bilibili.com/");
 curl_easy_setopt(c,CURLOPT_USERAGENT,"Mozilla/5.0");
 curl_easy_setopt(c,CURLOPT_ACCEPT_ENCODING,"gzip");
 if(login){unlink(tmp);curl_easy_setopt(c,CURLOPT_COOKIEFILE,"");curl_easy_setopt(c,CURLOPT_COOKIEJAR,tmp);}
 else if(access(jar,F_OK)==0)curl_easy_setopt(c,CURLOPT_COOKIEFILE,jar);
 curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,collect);curl_easy_setopt(c,CURLOPT_WRITEDATA,&s);
 auto r=curl_easy_perform(c);long status=0;curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);
 curl_easy_cleanup(c);
 if(r!=CURLE_OK)throw string("连接失败，请检查 Wi-Fi 和时间");
 if(status!=200)throw string("服务不可用  ")+to_string(status);
 Doc doc(cJSON_Parse(s.c_str()),cJSON_Delete);
 if(!doc)throw string("无法解析响应");
 int code=number(doc.get(),"code");
 if(code==-404)throw string("该视频暂不可用  ·  -404");
 if(code!=0)throw string("B 站接口返回 ")+to_string(code);
 return doc;
}
struct Video{string title,author,bv,cid,pic;int seconds;};
Video item(J p){
 auto id=field(p,"cid");
 if(!cJSON_IsNumber(id)||str(p,"bvid").empty())throw string("视频信息不完整");
 return {str(p,"title"),str(field(p,"owner"),"name"),str(p,"bvid"),to_string((long long)id->valuedouble),str(p,"pic"),number(p,"duration")};
}
string escape(string s){
 auto v=curl_easy_escape(nullptr,s.c_str(),s.size());if(!v)throw string("编码失败");
 string r=v;curl_free(v);return r;
}
string urls(J p){
 string url=str(p,"baseUrl");
 if(url.empty())url=str(p,"base_url");
 if(url.find("https://")!=0)return {};
 J list=field(p,"backupUrl");if(!list)list=field(p,"backup_url");
 J b;cJSON_ArrayForEach(b,list){
   if(cJSON_IsString(b)&&!strncmp(b->valuestring,"https://",8)&&url.size()+strlen(b->valuestring)<3950)url+="\n"+string(b->valuestring);
 }
 return url;
}
string stream(const Video&v){
 string base=api+"player/playurl?bvid="+escape(v.bv)+"&cid="+v.cid;
 try{
 auto mpd=get(base+"&qn=32&fnval=16");
 auto dash=field(field(mpd.get(),"data"),"dash");
 J it;
 string video,audio,low;
 cJSON_ArrayForEach(it,field(dash,"video")){
    if(str(it,"codecs").rfind("avc1",0))continue;
    if(number(it,"id")==32)video=urls(it);
    else if(number(it,"id")==16)low=urls(it);
 }
 cJSON_ArrayForEach(it,field(dash,"audio")){
    if(str(it,"codecs").rfind("mp4a",0))continue;
    if(audio.empty()||number(it,"id")==30232)audio=urls(it);
 }
 if(!audio.empty()){
    if(!video.empty()){
       string first=video+"\n\n"+audio;
       if(!low.empty())first+="\n\n\n"+low+"\n\n"+audio;
       return first;
    }
    if(!low.empty())return low+"\n\n"+audio;
 }
 }catch(const string&e){
    if(e.find("-404")!=string::npos||e.find("接口返回")!=string::npos)throw;
 }

 auto doc=get(api+"player/playurl?bvid="+escape(v.bv)+"&cid="+v.cid+"&qn=16&fnval=0&platform=html5");
 auto d=field(doc.get(),"data");auto l=field(d,"durl");
 auto url=str(cJSON_GetArrayItem(l,0),"url");
 if(cJSON_GetArraySize(l)!=1||url.find("https://")!=0||str(d,"format").find("mp4")==string::npos)throw string("没有可用的单段 MP4");
 J b;cJSON_ArrayForEach(b,field(cJSON_GetArrayItem(l,0),"backup_url")){
    if(cJSON_IsString(b)&&!strncmp(b->valuestring,"https://",8)&&url.size()+strlen(b->valuestring)<8188)url+="\n"+string(b->valuestring);
 }
 return url;
}
enum {FEED=1,QR,POLL,PLAY,BV,ACCOUNT};
struct Result{vector<Video> list;string msg,url,title,key,user,cid;bool logged=false;int code=-1;};
atomic<bool> ready{false};
bool busy=false,logged=false;
string qrurl,key,user,msg,typed;
int work=0;
uint32_t lastPoll=0;
vector<Video> items;
Result resultBuffer;Result*res=&resultBuffer;
thread *feedJob=nullptr,*imageJob=nullptr,*actionJob=nullptr;
void reap(thread*&job){if(job){job->join();delete job;job=nullptr;}}
lv_timer_t *pulse;
bool redraw=false;
struct Cover{
 vector<uint32_t> rgb;
 lv_image_dsc_t d{};
};
Cover decodeCover(string url){
 Cover img;
 if(url.find("http://")==0)url.replace(0,4,"https");
 if(url.find("https://")!=0)return img;
 auto host=url.substr(8,url.find('/',8)-8);
 if(host.size()<11||host.compare(host.size()-10,10,".hdslb.com")||host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-")!=string::npos)return img;
 url+="@212w_120h_1c.jpg";
 string bytes;
 auto c=curl_easy_init();if(!c)return img;
 curl_easy_setopt(c,CURLOPT_URL,url.c_str());curl_easy_setopt(c,CURLOPT_CAINFO,"/usr/share/glass/web-ca.pem");
 curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(c,CURLOPT_TIMEOUT,4L);
 curl_easy_setopt(c,CURLOPT_REFERER,"https://www.bilibili.com/");curl_easy_setopt(c,CURLOPT_USERAGENT,"Mozilla/5.0");
 curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,collect);curl_easy_setopt(c,CURLOPT_WRITEDATA,&bytes);
 auto err=curl_easy_perform(c);curl_easy_cleanup(c);if(err||bytes.empty())return img;
 auto tj=tjInitDecompress();if(!tj)return img;int w,h,s,cs;auto src=(unsigned char*)bytes.data();
 if(!tjDecompressHeader3(tj,src,bytes.size(),&w,&h,&s,&cs)&&w==212&&h==120){
   img.rgb.resize(w*h);
   if(tjDecompress2(tj,src,bytes.size(),(unsigned char*)img.rgb.data(),w,0,h,TJPF_BGRA,TJFLAG_FASTDCT))img.rgb.clear();
 }
 tjDestroy(tj);return img;
}
GlassScroll lane;
Obj parent=nullptr,caption=nullptr;
int saved=0,tab=0,nextPopular=1,fresh=1;
constexpr int step=237;
bool endReached=false;

vector<string> history;
struct FeedResult {
 vector<Video> list;string error;int mode=0,index=0;bool append=false,fallback=false,last=false;string term;
};
atomic<FeedResult*> delivery{};
bool fetching=false;

void draw();
string searchText;
struct FeedPage{vector<Video> list;int tab,pos,pn;bool end;string query;};
vector<FeedPage> stackPages;
string currentTerm;
bool cancelFeed=false,cancelLogin=false;
int searchPage=1;
string plain(string title){
 for(size_t i=0;(i=title.find('<',i))!=string::npos;){
    auto j=title.find('>',i);if(j==string::npos)break;
    title.erase(i,j+1-i);
 }
 for(auto pair:{make_pair("&quot;","\""),make_pair("&lt;","<"),make_pair("&gt;",">"),make_pair("&amp;","&")}){
    size_t i=0;while((i=title.find(pair.first,i))!=string::npos){title.replace(i,strlen(pair.first),pair.second);i++;}
 }
 return title;
}
int durationSec(string t){
 int cur=0,value=0;
 for(char c:t){
    if(c==':'){value=min(100000,value+cur)*60;cur=0;}
    else if(isdigit((unsigned char)c))cur=min(10000,cur*10+c-'0');
 }return value+cur;
}
void searchVideos(FeedResult&r,const string&query){
 auto doc=get(api+"web-interface/search/all/v2?page="+to_string(r.index)+"&keyword="+escape(query));
 auto data=field(doc.get(),"data");
 J group;J list=nullptr;cJSON_ArrayForEach(group,field(data,"result")){
    if(str(group,"result_type")=="video"){list=field(group,"data");break;}
 }
 J p;cJSON_ArrayForEach(p,list){
    string bv=str(p,"bvid"),pic=str(p,"pic");if(bv.empty())continue;
    if(pic.rfind("//",0)==0)pic="https:"+pic;
    r.list.push_back({plain(str(p,"title")),str(p,"author"),bv,"",pic,durationSec(str(p,"duration"))});
 }
 r.last=(number(data,"numPages")>0&&r.index>=number(data,"numPages"))||r.list.empty();
 r.index++;
}
void fetch(bool append,int mode){
 if(fetching||busy||!qrurl.empty())return;
 fetching=true;
 if(!append)msg="正在刷新…";
 int serial=fresh++,idx=mode==2?(append?searchPage:1):nextPopular;
 vector<string> skip=history;
 for(auto&v:items)skip.push_back(v.bv);
 feedJob=new thread([serial,idx,append,mode,term=searchText,skip=move(skip)]{
    auto*r=new FeedResult;r->mode=mode;r->append=append;r->index=idx;
    try{
        auto collectList=[&](J list,bool rec){
            J p;
            cJSON_ArrayForEach(p,list){
                if(rec&&str(p,"goto")!="av")continue;
                if(!cJSON_IsNumber(field(p,"cid"))||str(p,"bvid").empty()||str(p,"title").empty())continue;
                auto v=item(p);
                if(find(skip.begin(),skip.end(),v.bv)!=skip.end())continue;
                if(any_of(r->list.begin(),r->list.end(),[&](const Video&a){return a.bv==v.bv;}))continue;
                r->list.push_back(move(v));
            }
        };
        if(mode==2){r->term=term;searchVideos(*r,term);}
        if(mode==0){
            try{
                auto n=to_string(serial);
                auto doc=get(api+"web-interface/index/top/feed/rcmd?fresh_type=3&ps=20&fresh_idx="+n+"&fresh_idx_1h="+n);
                collectList(field(field(doc.get(),"data"),"item"),true);
            }catch(const string&){r->fallback=true;}
        }
        if(mode!=2&&r->list.empty()){
            r->fallback=mode==0;
            for(int k=0;k<2&&r->list.empty();k++){
                int current=r->index;r->index=current>=25?1:current+1;
                auto doc=get(api+"web-interface/popular?pn="+to_string(current)+"&ps=20");
                auto l=field(field(doc.get(),"data"),"list");
                if(!cJSON_GetArraySize(l))r->index=1;
                collectList(l,false);
            }
        }
        if(r->list.empty())r->error=mode==2?"没有更多搜索结果":"暂时没有新视频，点刷新重试";
    }catch(const string&e){r->error=e;}catch(...){r->error="刷新失败，请重试";}
    delivery.store(r);
 });
}
map<int,Cover> covers;
struct Photo{int generation,index;Cover image;};
atomic<Photo*> readyImage{};
int generation=0;bool loading=false;
void pictures(){
 if(auto p=readyImage.exchange(nullptr)){
    reap(imageJob);
    loading=false;
    if(p->generation==generation&&p->index>=0&&p->index<(int)items.size()){
        covers[p->index]=move(p->image);
        if(!covers[p->index].rgb.empty())lane.redraw(p->index/2);
    }
    delete p;
 }
 if(loading||busy||!lane.active()||lane.moving())return;
 int start=lane.first()*2;
 for(auto it=covers.begin();it!=covers.end();){
    if(it->first<start-4||it->first>start+11)it=covers.erase(it);else ++it;
 }
 for(int delta:{0,1,2,3,4,5,6,7,-2,-1}){
    int i=start+delta;
    if(i<0||i>=(int)items.size()||covers.count(i))continue;
    loading=true;
    imageJob=new thread([i,g=generation,url=items[i].pic]{
        auto*r=new Photo{g,i,{}};
        try{r->image=decodeCover(url);}catch(...){}
        readyImage.store(r);
    });break;
 }
}
void accept(){
 if(lane.held||busy||!qrurl.empty())return;
 unique_ptr<FeedResult> r(delivery.exchange(nullptr));if(!r)return;reap(feedJob);
 fetching=false;
 if(cancelFeed){cancelFeed=false;msg.clear();return;}
 if(r->mode==2){
    fprintf(stderr,"keyword search items=%zu page=%d %s\n",r->list.size(),r->index-1,r->error.empty()?"ok":"failed");

 }else nextPopular=r->index;
 if(r->list.empty()){msg=r->error;endReached=r->append;if(tab==2)searchText=currentTerm;return;}
 auto old=items.size();int duplicates=0;
 for(auto&v:r->list){
    for(auto&f:items)if(f.bv==v.bv)++duplicates;
    history.push_back(v.bv);
 }
 if(history.size()>100)history.erase(history.begin(),history.end()-100);
 ofstream file("/run/glass-feed.history");chmod("/run/glass-feed.history",0600);file<<fresh<<" "<<nextPopular<<"\n";
 for(auto&k:history)file<<k<<"\n";
 if(!r->append){
    if(!items.empty()&&((r->mode==2&&(tab!=2||currentTerm!=r->term))||(r->mode==1&&tab!=1))){
       if(stackPages.size()>=4)stackPages.erase(stackPages.begin()+1);
       stackPages.push_back({move(items),tab,lane.position(),searchPage,endReached,currentTerm});
    }
    if(r->mode==0)stackPages.clear();
    items.clear();saved=0;
 }else saved=lane.position();
 if(r->mode==2){currentTerm=searchText=r->term;searchPage=r->index;}
 for(auto&v:r->list)items.push_back(move(v));
 bool reset=items.size()>100||!r->append;
 if(items.size()>100){items.erase(items.begin(),items.begin()+20);saved=max(0,saved-10*step);}
 endReached=r->last;tab=r->mode;
 msg=tab==2?"搜索  ·  "+r->term:r->fallback?"推荐暂无更新，已补充热门":(r->append?"":"已更新 "+to_string(r->list.size())+" 条");
 fprintf(stderr,"feed %s mode=%d previous=%zu added=%zu duplicates=%d total=%zu fallback=%d\n",r->append?"append":"refresh",tab,old,r->list.size(),duplicates,items.size(),int(r->fallback));
 if(reset||!lane.active()){
    ++generation;lv_obj_clean(H->root);covers.clear();draw();
 }else{
    if(old%2)lane.redraw(old/2);
    lane.resize((items.size()+1)/2);
 }
}
void cover(int x,int y,int i){
 auto found=covers.find(i);if(found==covers.end())return;auto&c=found->second;if(c.rgb.empty())return;
 auto&d=c.d;d.header.magic=LV_IMAGE_HEADER_MAGIC;d.header.cf=LV_COLOR_FORMAT_XRGB8888;d.header.w=212;d.header.h=120;d.header.stride=848;
 d.data_size=c.rgb.size()*4;d.data=(const uint8_t*)c.rgb.data();
 Obj img=lv_image_create(parent);lv_image_set_src(img,&d);lv_obj_set_pos(img,x,y);lv_obj_remove_flag(img,LV_OBJ_FLAG_CLICKABLE);
 lv_obj_set_style_radius(img,15,0);lv_obj_set_style_clip_corner(img,true,0);
}

void draw();
void request(int job,int i=0){
 if(busy)return;
 busy=true;work=job;
 if(job!=POLL)msg="正在连接…";
 auto token=key;
 Video v=job==PLAY?items[i]:Video{};
 actionJob=new thread([job,token,query=typed,v]()mutable{
   Result r;
   try{
     if(job==QR){
       auto doc=get(passport+"generate");auto data=field(doc.get(),"data");
       r.url=str(data,"url");r.key=str(data,"qrcode_key");
       if(r.url.rfind("https://",0)||r.key.empty()||r.url.size()>448)throw string("二维码不可用");
       r.code=0;
     }else if(job==POLL){
       auto doc=get(passport+"poll?qrcode_key="+escape(token),true);
       r.code=number(field(doc.get(),"data"),"code");
       if(r.code==0){
         if(chmod(tmp,0600)||rename(tmp,jar))throw string("无法保存会话");
         r.logged=true;
       }else unlink(tmp);
     }else if(job==ACCOUNT){
       auto doc=get(api+"web-interface/nav");auto data=field(doc.get(),"data");
       r.logged=cJSON_IsTrue(field(data,"isLogin"));r.user=str(data,"uname");
     }else{
       if(job==BV||v.cid.empty()){
         auto doc=get(api+"web-interface/view?bvid="+escape(job==BV?query:v.bv));
         v=item(field(doc.get(),"data"));
       }
       r.url=stream(v);r.title=v.title;r.cid=v.cid;
     }
   }catch(const string&e){r.msg=e;}catch(...){r.msg="请求失败";}
   *res=move(r);ready.store(true);
 });
}
void tick(lv_timer_t*){
 if(lv_obj_has_flag(H->root,LV_OBJ_FLAG_HIDDEN))return;
 if(redraw){redraw=false;draw();}
 if(qrurl.empty()&&lane.active()){
    lane.tick();
    if(lane.refresh){lane.refresh=false;fetch(false,tab);}

    accept();pictures();
    if(!endReached&&!fetching&&!busy&&!items.empty()&&lane.limit()-lane.position()<390)fetch(true,tab);
    if(caption){
        string line=lane.pull?(lane.pull>=52?"松开刷新":"下拉刷新"):busy?msg:fetching?(lane.position()>0?"正在加载…":"正在刷新…"):
            !msg.empty()?msg:logged?"已登录  ·  480p / 360p 自动":"下拉刷新  ·  480p / 360p 自动";
        if(line!=lv_label_get_text(caption))lv_label_set_text(caption,line.c_str());
    }
 }
 if(ready.exchange(false)){
   reap(actionJob);
   busy=false;auto&r=*res;msg=r.msg;

   if(cancelLogin){cancelLogin=false;msg.clear();draw();return;}
   if(work==QR&&msg.empty()){qrurl=r.url;key=r.key;lastPoll=lv_tick_get();msg="使用哔哩哔哩手机端扫码";}
   if(work==POLL){
     lastPoll=lv_tick_get();
     if(r.code==86101&&msg.empty()){msg="使用哔哩哔哩手机端扫码";return;}
     if(r.code==86090&&msg.empty())msg="已扫码，请在手机上确认";
     else{qrurl.clear();key.clear();
       if(!r.logged&&msg.empty())msg="二维码失效，请重试";
       if(r.logged){logged=true;request(ACCOUNT);}
     }
   }else if(work==ACCOUNT){
     logged=r.logged;user=r.user;fetch(false,0);
   }else if((work==PLAY||work==BV)&&msg.empty()){
     if(H->size>=sizeof(glass_host)&&H->play_bili){
        if(H->play_bili(r.url.c_str(),r.title.c_str(),r.cid.c_str()))msg="请返回列表重试";
     }else if(H->size<offsetof(glass_host,play_bili)||!H->play_https||H->play_https(r.url.c_str(),r.title.c_str()))msg="请更新系统播放器";
   }
   if(work==ACCOUNT||work==QR||work==POLL)draw();
 }
 if(!qrurl.empty()&&!busy&&lv_tick_elaps(lastPoll)>2400)request(POLL);
}

lv_point_t down;
void pressed(lv_event_t*){lv_indev_get_point(lv_indev_active(),&down);}
void click(lv_event_t*e){
 if(busy)return;
 int id=(intptr_t)lv_event_get_user_data(e);
 lv_point_t up;lv_indev_get_point(lv_indev_active(),&up);
 if(down.x<36||down.x>443||down.y>=782){if(abs(up.x-down.x)>18||abs(up.y-down.y)>18)return;}
 if(abs(up.y-down.y)>26||abs(up.x-down.x)>26)return;

 if(id==1){
   if(logged){if(fetching)return;unlink(jar);unlink(tmp);user.clear();logged=false;msg="已退出本机登录";items.clear();stackPages.clear();history.clear();unlink("/run/glass-feed.history");++generation;saved=0;fetch(false,0);}
   else request(QR);
 }else if(id==2){fetch(false,0);return;}
 else if(id==3){
   if(fetching)return;
   H->input(tab==2?searchText.c_str():"",0,[](const char*t){
     if(!t||busy)return;
     typed=t;auto at=typed.find("BV");
     if(typed.find_first_not_of(" ")==string::npos){msg="请输入关键词或 BV 号";draw();return;}
     if(at!=string::npos&&typed.size()>=at+12&&all_of(typed.begin()+at,typed.begin()+at+12,[](unsigned char c){return isalnum(c);})){
        typed=typed.substr(at,12);request(BV);
     }else{searchText=typed;fetch(false,2);}
     draw();
   });return;
 }else if(id==4){fetch(false,1);return;}
 else if(id==5){fetch(false,tab);return;}
 else if(id==6){qrurl.clear();key.clear();msg.clear();}
 redraw=true;
}
Obj box(int x,int y,int w,int h,int color,int cmd=-1){
 auto o=lv_obj_create(parent);lv_obj_remove_style_all(o);
 lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
 lv_obj_set_style_bg_color(o,lv_color_hex(color),0);lv_obj_set_style_bg_opa(o,h==30?169:h==228?178:212,0);
 if(h!=120){
    lv_obj_set_style_border_width(o,1,0);lv_obj_set_style_border_opa(o,h==228?45:57,0);
    lv_obj_set_style_border_color(o,lv_color_hex(0xe4f0ff),0);
 }
 lv_obj_set_style_radius(o,23,0);
 if(cmd>=0){
    lv_obj_add_event_cb(o,pressed,LV_EVENT_PRESSED,nullptr);
    lv_obj_add_event_cb(o,click,LV_EVENT_CLICKED,(void*)(intptr_t)cmd);
    lv_obj_set_style_bg_opa(o,145,LV_STATE_PRESSED);
 }else lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);
 return o;
}
Obj text(int x,int y,int w,string s,int px,int color=0xffffff,bool left=false,int lines=1){
 auto o=lv_label_create(parent);lv_obj_remove_style_all(o);
 lv_obj_set_style_text_font(o,H->font(px),0);lv_obj_set_style_text_color(o,lv_color_hex(color),0);
 lv_obj_set_style_text_align(o,left?LV_TEXT_ALIGN_LEFT:LV_TEXT_ALIGN_CENTER,0);
 lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);lv_label_set_long_mode(o,LV_LABEL_LONG_DOT);
 lv_obj_set_width(o,w);lv_obj_set_height(o,H->font(px)->line_height*lines+2);
 lv_label_set_text(o,s.c_str());lv_obj_set_pos(o,x,y);return o;
}
void button(int x,int y,int w,string s,int cmd,int col=0x35496d){
 box(x,y,w,56,col,cmd);text(x,y+11,w,s,20);
}
void showQR(){
 static vector<uint32_t> pix;
 static lv_image_dsc_t pic;
 uint8_t a[qrcodegen_BUFFER_LEN_FOR_VERSION(18)],b[sizeof a];
 if(!qrcodegen_encodeText(qrurl.c_str(),a,b,qrcodegen_Ecc_LOW,1,18,qrcodegen_Mask_AUTO,true)){msg="无法生成二维码";return;}
 int n=qrcodegen_getSize(b),scale=362/(n+8),w=scale*(n+8);
 pix.assign(w*w,0xffffffff);
 for(int y=0;y<n;y++)for(int x=0;x<n;x++)if(qrcodegen_getModule(b,x,y)){
    for(int j=0;j<scale;j++)fill_n(&pix[((y+4)*scale+j)*w+(x+4)*scale],scale,0xff000000);
 }
 pic.header.magic=LV_IMAGE_HEADER_MAGIC;pic.header.cf=LV_COLOR_FORMAT_XRGB8888;pic.header.w=w;pic.header.h=w;
 pic.header.stride=4*w;pic.data_size=w*w*4;pic.data=(const uint8_t*)pix.data();
 auto obj=lv_image_create(H->root);lv_image_set_src(obj,&pic);lv_obj_set_pos(obj,(480-w)/2,255-w/2);
}
void row(Obj obj,int line){
 parent=obj;
 for(int i=0;i<2&&2*line+i<(int)items.size();++i){
    int j=2*line+i,y=0,x=16+228*i;auto&v=items[j];
    box(x,y,220,228,0x203552);
    box(x+4,y+4,212,120,0x314b68);text(x+4,y+41,212,"▶",26,0xb3cce6);
    cover(x+4,y+4,j);
    text(x+11,y+129,200,v.title,19,0xffffff,true,2);
    text(x+11,y+193,197,v.author,16,0xb2cbe4,true);
    char d[32];snprintf(d,sizeof(d),"%d:%02d",v.seconds/60,v.seconds%60);
    box(x+141,y+89,69,30,0x152132);text(x+141,y+95,69,d,-15);
 }

 parent=H->root;
}
void draw(){
 if(lane.active()&&!items.empty())saved=lane.position();
 lv_obj_clean(H->root);if(items.empty())covers.clear();parent=H->root;caption=nullptr;
 if(!qrurl.empty()){
    text(15,8,450,"扫码登录",26);showQR();
    text(14,459,452,msg,21);
    text(14,517,452,"登录状态保存在本机，请只用可信电脑调试",17,0xbad5f2);
    button(140,581,200,"取消",6);return;
 }
 button(18,0,92,"推荐",2,tab==0?0xdd5078:0x35496d);
 button(118,0,92,"热门",4,tab==1?0xdd5078:0x35496d);
 button(218,0,104,"搜索/BV",3,tab==2?0xdd5078:0x35496d);button(330,0,132,logged?"退出登录":"扫码登录",1);
 caption=text(23,66,320,msg,17,0xcce2ff,true);
 box(355,59,105,42,0x35496d,5);text(385,66,69,"刷新",18,0xffcbda);
 static const lv_point_precise_t pts[]={{18,5},{14,2},{9,1},{4,3},{1,8},{2,14},{6,18},{12,19},{17,16},{19,12}};
 static const lv_point_precise_t arrow[]={{18,0},{18,6},{12,6}};
 for(int i=0;i<2;i++){
    Obj line=lv_line_create(H->root);lv_obj_remove_style_all(line);
    lv_line_set_points(line,i?arrow:pts,i?3:10);lv_obj_set_pos(line,368,70);
    lv_obj_set_style_line_width(line,3,0);lv_obj_set_style_line_rounded(line,true,0);
    lv_obj_set_style_line_color(line,lv_color_hex(0xffcbda),0);lv_obj_remove_flag(line,LV_OBJ_FLAG_CLICKABLE);
 }
 lane.init(H->root,107,567,step,(items.size()+1)/2,saved);
 lane.build=row;
 lane.hit=[](int x,int y){
    if(busy||y<0||y%step>=228||x<16||x>=464||(x-16)%228>=220)return;
    int i=y/step*2+(x-16)/228;
    if(i<(int)items.size()){saved=lane.position();request(PLAY,i);}
 };
 lane.canRefresh=true;lane.paint();
}
}
extern "C" int glass_back_v1(){
 if(!qrurl.empty()||(busy&&work==QR)){
   cancelLogin=busy;qrurl.clear();key.clear();msg.clear();draw();return 1;
 }
 if(busy&&(work==PLAY||work==BV)){cancelLogin=true;msg="已取消播放";return 1;}
 if(stackPages.empty())return 0;
 if(fetching)cancelFeed=true;
 auto a=move(stackPages.back());stackPages.pop_back();
 items=move(a.list);saved=a.pos;tab=a.tab;searchPage=a.pn;endReached=a.end;currentTerm=searchText=a.query;
 msg=tab==2?"搜索  ·  "+currentTerm:"";++generation;
 lv_obj_clean(H->root);covers.clear();draw();return 1;
}
extern "C" void glass_reopen_v1(){
 if(qrurl.empty()&&!busy&&!fetching)fetch(false,tab==2?0:tab);
}
extern "C" int glass_app_v1(const glass_host*h){
 H=h;mkdir("/userdata/.glass-bili",0700);chmod("/userdata/.glass-bili",0700);
 ifstream file("/run/glass-feed.history");string id;
 if(file>>fresh>>nextPopular)while(file>>id&&history.size()<100)history.push_back(id);
 pulse=lv_timer_create(tick,18,nullptr);
 if(access(jar,F_OK)==0)request(ACCOUNT);else fetch(false,0);
 draw();return 0;
}

extern "C" void glass_state_v1(int state){
 if(state==GLASS_FOREGROUND)lv_timer_resume(pulse);else lv_timer_pause(pulse);
}
extern "C" int glass_release_v1(){
 if((feedJob&&!delivery.load())||(actionJob&&!ready.load())||(imageJob&&!readyImage.load()))return 0;
 reap(feedJob);reap(actionJob);reap(imageJob);
 delete delivery.exchange(nullptr);delete readyImage.exchange(nullptr);
 lv_timer_delete(pulse);pulse=nullptr;return 1;
}
