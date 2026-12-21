#include "glass.h"
#include "glass_scroll.hpp"
#include "tinyxml2.h"
#include "miniz.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <vector>
using namespace std;
using namespace tinyxml2;
namespace fs=std::filesystem;
namespace {
const glass_host* H;
using Obj=lv_obj_t*;
Obj parent,percent;
GlassScroll flow;
lv_timer_t *pulse;bool redraw=false;
int inset=0;
int sizePx=23,theme=0,base=0,selected=-1;
size_t pos=0,after=0;
string body,err,savepath;
vector<string> books;
vector<size_t> starts;
constexpr size_t limit=6*1024*1024;
void draw();
void event(lv_event_t*);
Obj box(int x,int y,int w,int h,int color,int radius=22,int cmd=-1){
 auto o=lv_obj_create(parent);lv_obj_remove_style_all(o);
 lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
 lv_obj_set_style_bg_color(o,lv_color_hex(color),0);lv_obj_set_style_bg_opa(o,color?245:0,0);
 lv_obj_set_style_radius(o,radius,0);
 if(cmd>=0){
    lv_obj_add_event_cb(o,event,LV_EVENT_CLICKED,(void*)(intptr_t)cmd);
    lv_obj_set_style_bg_opa(o,143,LV_STATE_PRESSED);
 }else lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);
 return o;
}
Obj text(int x,int y,int w,string s,int px,int color=0xffffff,bool left=false){
 auto o=lv_label_create(parent);lv_obj_remove_style_all(o);
 lv_obj_set_style_text_font(o,H->font(px),0);lv_obj_set_style_text_color(o,lv_color_hex(color),0);
 lv_obj_set_style_text_align(o,left?LV_TEXT_ALIGN_LEFT:LV_TEXT_ALIGN_CENTER,0);
 lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);lv_label_set_long_mode(o,LV_LABEL_LONG_DOT);
 lv_obj_set_width(o,w);lv_obj_set_height(o,H->font(px)->line_height+2);
 lv_label_set_text(o,s.c_str());lv_obj_set_pos(o,x,y);return o;
}
void button(int x,int y,int w,string s,int cmd,int col=0x344c6d){
 box(x,y,w,55,col,22,cmd);text(x,y+11,w,s,20);
}
void scan(){
 books.clear();error_code ec;
 for(auto root:{"/mnt/sdcard"}){
  fs::recursive_directory_iterator it(root,fs::directory_options::skip_permission_denied,ec),end;
  for(int n=0;!ec&&it!=end&&n<16000&&books.size()<512;it.increment(ec),++n){
   auto p=it->path();string name=p.filename().string();
   if(it.depth()>8||name[0]=='.'||name=="System Volume Information"||name=="GlassData"||name=="GlassCache"){it.disable_recursion_pending();continue;}
   string ext=p.extension().string();for(auto&c:ext)c=tolower((unsigned char)c);
   if((ext==".txt"||ext==".epub")&&fs::is_regular_file(it->symlink_status(ec)))books.push_back(p.string());
  }
 }
 sort(books.begin(),books.end());if(base>=(int)books.size()*102)base=0;
}
bool utf8(const string&s){
 for(size_t i=0;i<s.size();){
    unsigned c=(unsigned char)s[i++];if(!c)return false;if(c<128)continue;
    int n=c>=0xf0?3:c>=0xe0?2:1;
    if(c<194||c>244||i+n>s.size())return false;
    unsigned a=(unsigned char)s[i];
    if((c==224&&a<160)||(c==237&&a>=160)||(c==240&&a<144)||(c==244&&a>=144))return false;
    while(n--)if((s[i++]&192)!=128)return false;
 }return true;
}
string decode(string data){
 if(data.compare(0,3,"\xef\xbb\xbf")==0)data.erase(0,3);
 if(utf8(data))return data;
 if(data.find('\0')!=string::npos)throw "不支持此文本编码";
 ifstream table(string(H->assets)+"/gbk.bin",ios::binary);
 vector<uint16_t> gb(126*191);
 if(!table.read((char*)gb.data(),gb.size()*2))throw "缺少 GBK 字表";
 string out;
 for(size_t i=0;i<data.size();i++){
    unsigned a=(unsigned char)data[i];if(a<128){out+=char(a);continue;}
    unsigned u=0xfffd,b=i+1<data.size()?(unsigned char)data[i+1]:0;
    if(a>=129&&a<255&&b>=64&&b<255){u=gb[(a-129)*191+b-64];i++;}
    if(u>2047){out+=char(224|(u>>12));out+=char(128|((u>>6)&63));}
    else out+=char(192|(u>>6));
    out+=char(128|(u&63));if(out.size()>limit)throw "文本过大";
 }return out;
}
string tag(XMLNode*n){
 string t=n->Value()?n->Value():"";return t.substr(t.rfind(':')+1);
}
XMLElement* findNode(XMLNode*p,const string&name){
 if(!p)return nullptr;
 for(auto n=p->FirstChildElement();n;n=n->NextSiblingElement()){
    if(tag(n)==name)return n;
    if(auto q=findNode(n,name))return q;
 }return nullptr;
}
void lines(XMLNode*n,string&out){
 for(auto p=n->FirstChild();p;p=p->NextSibling()){
    if(p->ToText())out+=p->Value();
    if(p->ToElement()){
      string t=tag(p);if(t=="style"||t=="script"||t=="head")continue;
      lines(p,out);
      if(t=="br"||t=="p"||t=="div"||t=="li"||t=="section"||(t.size()==2&&t[0]=='h'))out+='\n';
    }
    if(out.size()>limit)throw "书籍文字超过 6 MiB";
 }
}
struct Zip{
 mz_zip_archive z{};size_t total=0;
 ~Zip(){mz_zip_reader_end(&z);}
 string get(string name){
    mz_zip_archive_file_stat st{};
    int i=mz_zip_reader_locate_file(&z,name.c_str(),nullptr,0);
    if(i<0||!mz_zip_reader_file_stat(&z,i,&st)||st.m_is_encrypted||st.m_uncomp_size>1024*1024||(total+=st.m_uncomp_size)>12*1024*1024)throw "缺少章节、加密或文件过大";
    string r(st.m_uncomp_size,'\0');
    if(!mz_zip_reader_extract_to_mem(&z,i,r.data(),r.size(),0))throw "章节解压失败";
    return r;
 }
};
string epub(string path){
 Zip zip;
 if(!mz_zip_reader_init_file(&zip.z,path.c_str(),0)||mz_zip_reader_get_num_files(&zip.z)>4096)throw "无法打开 EPUB";
 XMLDocument op;
 op.Parse(zip.get("META-INF/container.xml").c_str());
 auto root=findNode(&op,"rootfile");
 if(!root||!root->Attribute("full-path"))throw "缺少 EPUB 根文件";
 string opf=root->Attribute("full-path");op.Parse(zip.get(opf).c_str());
 auto man=findNode(&op,"manifest"),spine=findNode(&op,"spine");
 if(!man||!spine)throw "缺少章节目录";
 map<string,string> files;
 for(auto p=man->FirstChildElement();p;p=p->NextSiblingElement()){
   if(p->Attribute("id")&&p->Attribute("href"))files[p->Attribute("id")]=p->Attribute("href");
 }
 string out;
 for(auto p=spine->FirstChildElement();p;p=p->NextSiblingElement()){
   if(!p->Attribute("idref"))continue;
   string h=files[p->Attribute("idref")];h=h.substr(0,h.find('#'));if(h.empty())continue;
   for(size_t i=0;i+2<h.size();++i)if(h[i]=='%'&&isxdigit(h[i+1])&&isxdigit(h[i+2]))h.replace(i,3,1,char(strtol(h.substr(i+1,2).c_str(),nullptr,16)));
   auto data=zip.get((fs::path(opf).parent_path()/h).lexically_normal().string());
   for(size_t k=0;(k=data.find("&nbsp;",k))!=string::npos;)data.replace(k,6," ");
   XMLDocument doc;doc.Parse(data.c_str());
   auto b=findNode(&doc,"body");if(!b)throw "不支持此章节排版";
   lines(b,out);out+="\n";
 }
 if(!utf8(out))throw "EPUB 章节编码有误";
 return out;
}
void openbook(int idx){
 body.clear();err.clear();string p=books[idx];
 try{
   if(tolower(p.back())=='t'){
    auto len=fs::file_size(p);if(len>limit)throw "文本超过 6 MiB";
    string raw(len,'\0');if(!ifstream(p,ios::binary).read(raw.data(),len))throw "无法读取文件";
    body=decode(move(raw));
   }else body=epub(p);
   body.erase(remove(body.begin(),body.end(),'\r'),body.end());
   if(body.empty())throw "没有可读文字";
   uint32_t hash=2166136261u;for(unsigned char c:p)hash=(hash^c)*16777619u;
   savepath=string(H->data)+"/"+to_string(hash)+".pos";
   inset=0;pos=0;ifstream(savepath)>>pos>>sizePx>>theme>>inset;
   if(pos>=body.size()||(body[pos]&192)==128)pos=0;
   sizePx=clamp(sizePx,17,32);theme=clamp(theme,0,2);starts={0};selected=idx;
 }catch(const char*e){err=e;}catch(...){err="无法打开此书";}
}

constexpr int paperHeight=476;
int pitch(){return H->font(sizePx)->line_height+7;}
size_t nextLine(size_t from){
 if(from>=body.size())return body.size();
 auto len=_lv_text_get_next_line(body.c_str()+from,H->font(sizePx),0,398,nullptr,LV_TEXT_FLAG_NONE);
 if(!len)return body.size();
 return min(body.size(),from+len);
}
void extend(){
 for(int i=0;i<90&&starts.back()<body.size();i++)starts.push_back(nextLine(starts.back()));
}
size_t lastWritten=string::npos;
int lastInset=-1;
uint32_t changed=0;
void save(){
 if(selected<0||savepath.empty())return;
 ofstream file(savepath+".new");
 file<<pos<<" "<<sizePx<<" "<<theme<<" "<<inset;file.close();
 if(file&&rename((savepath+".new").c_str(),savepath.c_str())==0){lastWritten=pos;lastInset=inset;}
}
void update(){
 if(selected<0||!flow.active()||starts.size()<2)return;
 int first=flow.first(),end=min(first+1+paperHeight/pitch(),(int)starts.size()-1);
 pos=starts[first];inset=flow.position()%pitch();after=starts[end];
 flow.progress(pos,after,body.size());
 int ratio=100*after/body.size();string s=to_string(ratio)+"%";
 if(percent&&s!=lv_label_get_text(percent))lv_label_set_text(percent,s.c_str());
}
void tick(lv_timer_t*){
 if(lv_obj_has_flag(H->root,LV_OBJ_FLAG_HIDDEN)){
   if(selected>=0&&(pos!=lastWritten||inset!=lastInset))save();
   return;
 }
 if(redraw){redraw=false;draw();}
 flow.tick();
 if(selected<0||!flow.active())return;
 if(flow.limit()-flow.position()<paperHeight*2&&starts.back()<body.size()){
    extend();flow.resize(starts.size()-1);
 }
 update();
 if(!flow.moving()&&((flow.first()<12&&starts[0]>0)||flow.first()>1000)){draw();update();}
 if(pos!=lastWritten||inset!=lastInset){
    if(flow.moving())changed=lv_tick_get();
    else if(lv_tick_elaps(changed)>220)save();
 }
}
void draw(){
 lv_obj_clean(H->root);parent=H->root;percent=nullptr;
 if(selected<0){
    text(27,14,280,"墨汀书架  ·  "+to_string(books.size()),24,0xffffff,true);button(348,3,109,"刷新",7);
    flow.init(H->root,75,545,102,books.size(),base);
    flow.build=[](Obj row,int i){
      parent=row;string p=books[i];bool txt=tolower(p.back())=='t';
      box(22,0,436,92,0x243a59,24);box(39,13,56,66,txt?0x317cb8:0xba6547,9);
      text(39,32,56,txt?"TXT":"EPUB",-15);text(113,8,322,fs::path(p).stem().string(),22,0xffffff,true);
      text(114,49,306,p.find("/mnt/")==0?"TF 卡":"内部存储",17,0xb9d3ed,true);
      parent=H->root;
    };
    flow.hit=[](int x,int y){
      if(x<22||x>458||y<0||y%102>92||y/102>=(int)books.size())return;
      base=flow.position();openbook(y/102);draw();
    };
    flow.paint();
    if(books.empty())text(18,293,444,"请将 TXT 或 EPUB 放入 Media / Books",20);
    text(24,630,432,err.empty()?"TF 卡  ·  TXT / EPUB":err,17,err.empty()?0xcadeef:0xffb980);return;
 }
 int paper[]={0xfff3da,0x121f33,0xe1f2e9};
 int ink=theme==1?0xd0dfef:0x243243;
 box(15,0,450,588,paper[theme],26);
 text(39,15,310,fs::path(books[selected]).stem().string(),18,ink,true);
 percent=text(350,16,93,"",-18,ink);
 // Anchor on a byte boundary. Reconstruct only a short prefix, even for a very large book.
 size_t begin=pos>4096?pos-4096:0;
 while(begin<pos&&(body[begin]&192)==128)++begin;
 starts.clear();starts.push_back(begin);
 while(starts.back()<pos)starts.push_back(min(pos,nextLine(starts.back())));
 int start=(int(starts.size())-1)*pitch()+clamp(inset,0,pitch()-1);
 extend();
 flow.init(H->root,59,paperHeight,pitch(),starts.size()-1,start);
 flow.build=[ink](Obj row,int i){
    parent=row;
    string line=body.substr(starts[i],starts[i+1]-starts[i]);
    while(!line.empty()&&(line.back()=='\n'||line.back()=='\r'))line.pop_back();
    text(40,0,401,line,sizePx,ink,true);parent=H->root;
 };
 flow.hit=[](int x,int){
    int h=max(1,paperHeight/pitch())*pitch();
    flow.move(flow.position()+(x<240?-h:h));update();save();
 };
 flow.paint();update();
 text(28,545,424,"上下滑动阅读   ·   轻点左右翻页",16,ink);
 button(22,605,108,"书架",0);button(140,605,79,"A−",3);button(229,605,79,"A+",4);button(318,605,140,theme==0?"夜间":theme==1?"护眼":"纸张",5);
 save();
}
void event(lv_event_t*e){
 int cmd=(intptr_t)lv_event_get_user_data(e);
 if(!cmd){update();save();selected=-1;string().swap(body);scan();}
 else if(cmd==3||cmd==4){update();sizePx=clamp(sizePx+(cmd==3?-2:2),17,32);inset=0;}
 else if(cmd==5)theme=(theme+1)%3;
 else if(cmd==7){err.clear();scan();}
 redraw=true;
}
}
extern "C" int glass_app_v1(const glass_host*h){H=h;scan();draw();pulse=lv_timer_create(tick,18,nullptr);return 0;}

extern "C" int glass_back_v1(){
 if(selected<0)return 0;
 update();save();selected=-1;string().swap(body);scan();draw();return 1;
}

extern "C" void glass_state_v1(int state){
 if(state==GLASS_FOREGROUND)lv_timer_resume(pulse);
 else{lv_timer_pause(pulse);if(selected>=0){update();save();}}
}
extern "C" int glass_release_v1(){
 lv_timer_delete(pulse);pulse=nullptr;return 1;
}
