#include <curl/curl.h>
#include <ft2build.h>
#include FT_FREETYPE_H
namespace dm {
struct Note{int at;string text;};
struct Chunk{int gen=0,seg=0;vector<Note> notes;bool ok=false;};
struct Reader{
    const unsigned char*p,*end;
    bool var(uint64_t&x){
        x=0;for(int n=0;n<64&&p<end;n+=7){
            unsigned b=*p++;x|=uint64_t(b&127)<<n;if(!(b&128))return true;
        }return false;
    }
    bool read(int&key,uint64_t&n,Reader&sub){
        uint64_t h;if(!var(h))return false;key=h>>3;sub={p,p};
        switch(h&7){
          case 0:return var(n);
          case 2:if(!var(n)||n>uint64_t(end-p))return false;sub={p,p+n};p+=n;return true;
          case 1:if(end-p<8)return false;p+=8;return true;
          case 5:if(end-p<4)return false;p+=4;return true;
          default:return false;
        }
    }
};
void parse(Chunk&out,const string&data){
    auto bytes=(const unsigned char*)data.data();
    Reader r{bytes,bytes+data.size()},item{},s{};int key;uint64_t n=0;
    while(r.p<r.end&&out.notes.size()<3600){
        if(!r.read(key,n,item))return;
        if(key!=1)continue;
        int at=0,mode=1;string text;
        while(item.p<item.end){
            if(!item.read(key,n,s))return;
            if(key==2)at=int(n);if(key==3)mode=int(n);
            if(key==7&&s.end>s.p&&s.end-s.p<=240)text.assign((const char*)s.p,s.end-s.p);
        }
        if(!text.empty()&&mode>=1&&mode<=5&&at>=0&&at<86400000)out.notes.push_back({at,move(text)});
    }
    stable_sort(out.notes.begin(),out.notes.end(),[](auto&a,auto&b){return a.at<b.at;});
    out.ok=true;
}
atomic<Chunk*> done{};bool fetching=false,enabled=false;
int gen=0,prev=-9999;string cid,state;
unique_ptr<Chunk> chunk;
size_t collect(char*b,size_t a,size_t m,void*v){
    auto&s=*(string*)v;if(s.size()+a*m>1536*1024)return 0;
    s.append(b,a*m);return a*m;
}
void request(int seg){
    fetching=true;
    thread([id=cid,serial=gen,seg]{
        auto r=new Chunk;r->gen=serial;r->seg=seg;
        string url="https://api.bilibili.com/x/v2/dm/web/seg.so?type=1&oid="+id+"&segment_index="+to_string(seg);
        auto c=curl_easy_init();string buf;
        if(c){
            curl_easy_setopt(c,CURLOPT_URL,url.c_str());
            curl_easy_setopt(c,CURLOPT_REFERER,"https://www.bilibili.com/");
            curl_easy_setopt(c,CURLOPT_CAINFO,"/usr/share/glass/web-ca.pem");
            curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(c,CURLOPT_TIMEOUT,7L);
            curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,collect);curl_easy_setopt(c,CURLOPT_WRITEDATA,&buf);
            auto err=curl_easy_perform(c);long code=0;curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&code);
            curl_easy_cleanup(c);
            if(!err&&code==200&&(buf.empty()||buf[0]!='{'))parse(*r,buf);
        }
        done.store(r);
    }).detach();
}
FT_Library library{};FT_Face face{};
struct Ribbon{
    int born=-9000,w=0;vector<uint8_t> mask;
    void prepare(const Note&note,int width){
        if(!library&&FT_Init_FreeType(&library))return;
        if(!face&&FT_New_Face(library,"/usr/share/glass/sc.otf",0,&face))return;
        FT_Set_Pixel_Sizes(face,0,width>600?22:18);int x=2;
        int maxW=min(518,width-8);if(maxW<40)return;
        vector<uint8_t> tmp(maxW*34);auto&s=note.text;
        for(size_t j=0;j<s.size();){
            unsigned cp=(unsigned char)s[j++];int k=cp<128?0:cp<224?1:cp<240?2:3;
            if(k)cp&=127>>(k+1);
            while(k--&&j<s.size())cp=(cp<<6)|(s[j++]&63);
            if(cp<32||FT_Load_Char(face,cp,FT_LOAD_RENDER))continue;
            auto g=face->glyph;auto&b=g->bitmap;
            if(x+int(b.width)+4>maxW)break;
            if(b.pixel_mode==FT_PIXEL_MODE_GRAY)
             for(int i=0;i<(int)b.rows;i++)for(int z=0;z<int(b.width);z++){
                int a=x+g->bitmap_left+z,y=26-g->bitmap_top+i;
                if(a>=0&&a<maxW&&y>=0&&y<34)tmp[y*maxW+a]=b.buffer[i*b.pitch+z];
             }
            x+=g->advance.x>>6;
        }
        w=min(maxW,x+3);mask.assign(w*34,0);born=note.at;
        for(int i=0;i<34;i++)memcpy(mask.data()+w*i,tmp.data()+maxW*i,w);
    }
    void paint(Bitmap&b,int t,int angle,int y){
        int bw=b.d.header.w,bh=b.d.header.h,W=angle?bh:bw,H=angle?bw:bh;
        int age=t-born;if(age<0||age>=5400||w==0||y+36>=H)return;
        int x=W-(W+w)*age/5400;
        for(int pass=0;pass<2;pass++)for(int j=0;j<34;j++)for(int i=0;i<w;i++){
            int m=mask[j*w+i];if(m<28)continue;
            int xx=x+i+(pass?0:2),yy=y+j+(pass?0:2);
            if(xx<0||xx>=W)continue;
            auto&pixel=b.pix[angle==90?xx*bw+bw-yy-1:angle==270?(bh-1-xx)*bw+yy:yy*bw+xx];
            unsigned a=m*(pass?225:180)/255,inv=256-a;
            unsigned c=pass?255*a:0;
            pixel=0xff000000|((((pixel&0xff00ff)*inv+c*65537)>>8)&0xff00ff)|((((pixel&0xff00)*inv+(c<<8))>>8)&0xff00);
        }
    }
} lanes[2];
size_t cursor=0;int lastAngle=-1,shown=0;
void reset(){for(auto&l:lanes)l.born=-9000;prev=-9999;cursor=0;}
void clear(){++gen;chunk.reset();state.clear();reset();shown=0;}
void toggle(){enabled=!enabled;clear();if(qa)fprintf(stderr,"danmaku enabled=%d\n",enabled);}
void paint(Bitmap&b,int t,int angle){
    if(auto r=done.exchange(nullptr)){
        fetching=false;
        if(r->gen==gen){
            chunk.reset(r);reset();state=!r->ok?"弹幕暂不可用":r->notes.empty()?"本段暂无弹幕":"";
            if(qa)fprintf(stderr,"danmaku segment=%d ok=%d entries=%zu\n",r->seg,r->ok,r->notes.size());
        }else delete r;
    }
    if(!enabled||cid.empty()||t<0)return;
    int seg=t/360000+1;
    if(!chunk||chunk->seg!=seg){if(!fetching)request(seg);return;}
    if(lastAngle!=angle||t<prev||t-prev>1200){
        reset();lastAngle=angle;
        while(cursor<chunk->notes.size()&&chunk->notes[cursor].at<t-2200)++cursor;
    }
    prev=t;
    while(cursor<chunk->notes.size()&&chunk->notes[cursor].at<=t){
        auto&n=chunk->notes[cursor++];
        for(auto&lane:lanes)if(t-lane.born>=5400){
            lane.prepare(n,angle?b.d.header.h:b.d.header.w);
            if(qa&&++shown%4==1)fprintf(stderr,"danmaku drawn=%d time=%d\n",shown,t);
            break;
        }
    }
    lanes[0].paint(b,t,angle,12);lanes[1].paint(b,t,angle,48);
}
}
