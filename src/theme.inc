namespace style {
constexpr int accents[]={0x489dff,0x8e78ff,0xeb598a,0x12b59e,0xe8913e};
constexpr char prefs[]="/userdata/.glass-theme",wallfile[]="/userdata/.glass-wall";
int wallpaper=0,tint=0,density=1,motion=1,prev=-1;
int opacity(){return density==0?65:density==1?112:182;}
void load(){
    ifstream f(prefs);int w,a,d,m;
    if(f>>w>>a>>d>>m){wallpaper=clamp(w,0,3);tint=clamp(a,0,4);density=clamp(d,0,2);motion=!!m;}
    BLUE=accents[tint];
}
bool save(){
    BLUE=accents[tint];prev=-1;
    string temp=string(prefs)+".new";
    ofstream out(temp);out<<wallpaper<<" "<<tint<<" "<<density<<" "<<motion<<"\n";out.close();
    return out&&rename(temp.c_str(),prefs)==0;
}
uint32_t shade(unsigned p,unsigned q,int mix){
    unsigned inv=256-mix;
    return 0xff000000|((((p&0xff00ff)*inv+(q&0xff00ff)*mix)>>8)&0xff00ff)|((((p&0xff00)*inv+(q&0xff00)*mix)>>8)&0xff00);
}
uint32_t variant(unsigned p,int n){
    unsigned r=(p>>16)&255,g=(p>>8)&255,b=p&255;
    if(n==1)return 0xff000000|((g*3/5)<<16)|((b*4/5)<<8)|(r/3+g/2+20);
    if(n==2)return 0xff000000|((b*9/10)<<16)|((g/3+r/3)<<8)|(r/2+58);
    return p|0xff000000;
}
void background(){
    int mode=page==HOME?0:page==PANEL?1:2;
    int key=mode+wallpaper*3;
    if(prev!=key){
        bool custom=false;
        if(wallpaper==3){
            back.resize(W,H);ifstream in(wallfile,ios::binary);
            custom=bool(in.read((char*)back.pix.data(),W*H*4));
        }
        if(!custom)texture("wall",back);
        if(back.pix.size()!=W*H){back.resize(W,H);fill(back.pix.begin(),back.pix.end(),INK);}
        if(!mode){
            for(auto&p:back.pix)p=shade(variant(p,wallpaper),0x091127,custom?77:29);
        }else{
            // 20 x 36 low-pass grid with bilinear upsampling, once on a page change.
            uint32_t tile[37][21]{};
            for(int j=0;j<36;j++)for(int i=0;i<20;i++){
                unsigned r=0,g=0,b=0;
                for(int y=0;y<24;y+=3)for(int x=0;x<24;x+=3){
                    auto p=variant(back.pix[min(H-1,j*24+y)*W+i*24+x],wallpaper);
                    r+=(p>>16)&255;g+=(p>>8)&255;b+=p&255;
                }
                tile[j][i]=shade((r/64<<16)|(g/64<<8)|b/64,0x08132b,mode==1?131:180);
            }
            for(auto&row:tile)row[20]=row[19];memcpy(tile[36],tile[35],sizeof tile[35]);
            for(int y=0;y<H;y++){
                uint32_t line[21];for(int i=0;i<=20;i++)line[i]=shade(tile[y/24][i],tile[y/24+1][i],y%24*256/24);
                for(int x=0;x<W;x++)back.pix[y*W+x]=shade(line[x/24],line[x/24+1],x%24*256/24);
            }
        }
        prev=key;
    }
    imageAt(240,427,back);
}
void card(int x,int y,int w,int h,int r){
    frost(block(x,y,w,h,r,0x14264a,opacity()));
    block(x+r,y+1,w-2*r,1,0,WHITE,59);
}
void enter(){
    if(playingMovie){bool online=remote;runtime::releaseVideo();under=online?APP:LIB;}
    openPage(THEME);
}
void draw(){
    heading("主题与动效");
    label(30,129,172,45,"桌面壁纸",23,WHITE,0);
    pill(278,126,174,51,"从相册选择",[]{if(!av::recording)library(PHOTO);else runtime::hint("请先结束录音");});
    Bitmap sample;texture("wall",sample);
    string names[]={"流光","青岚","暮霞","照片"};
    for(int i=0;i<4;i++){
        int x=22+i*112;
        auto o=frost(block(x,195,100,166,23,wallpaper==i?BLUE:WHITE,wallpaper==i?231:29));
        auto b=make_unique<Bitmap>();b->resize(86,110);
        bool ok=sample.pix.size()==W*H;
        if(i==3){ifstream f(wallfile,ios::binary);ok=ok&&bool(f.read((char*)sample.pix.data(),W*H*4));}
        if(ok){
            for(int j=0;j<110;j++)for(int k=0;k<86;k++)
                b->pix[j*86+k]=variant(sample.pix[(90+j*6)*W+25+k*5],i);
            imageAt(49,63,*b,0,o);thumbs.push_back(move(b));
        }else label(0,8,98,111,"+",36,SOFT,1,o);
        label(0,119,98,43,names[i],18,WHITE,1,o);
        action(x,195,100,166,[i,ok]{if(!ok){if(!av::recording)library(PHOTO);else runtime::hint("请先结束录音");return;}wallpaper=i;save();render();});
    }
    card(22,383,436,125,30);label(44,389,240,44,"强调色",21,WHITE,0);
    for(int i=0;i<5;i++){
        int x=73+i*83;frost(block(x-23,441,46,46,23,accents[i]));
        if(tint==i)icon(x,464,"check",30);
        action(x-36,430,72,71,[i]{tint=i;save();render();});
    }
    card(22,526,436,130,30);label(44,533,300,44,"玻璃透明度",21,WHITE,0);
    for(int i=0;i<3;i++)pill(38+i*137,584,129,52,i==0?"轻透":i==1?"标准":"浓郁",[i]{density=i;save();render();},density==i?BLUE:WHITE,density==i?217:39);
    card(22,675,436,89,30);label(44,675,230,89,"过渡动画",22,WHITE,0);
    pill(312,692,124,53,motion?"已开启":"已关闭",[]{motion=!motion;save();render();},motion?BLUE:WHITE,motion?210:39);
    label(0,772,W,42,"设置自动保存，返回桌面查看",17,SOFT);
}
void setPhoto(const string&path){
    if(runtime::freeKB()<24576||freemb("/userdata")<4){runtime::hint("空间不足，请先关闭闲置应用");return;}
    Bitmap source;if(!picture(path,source,1200,1200)){runtime::hint("无法使用此图片");return;}
    int w=source.d.header.w,h=source.d.header.h;
    int sw=min(w,max(1,h*W/H)),sh=min(h,max(1,w*H/W));
    string tmp=string(wallfile)+".new";ofstream out(tmp,ios::binary);chmod(tmp.c_str(),0600);
    for(int y=0;y<H;y++){
        uint32_t row[W];
        for(int x=0;x<W;x++){
            auto p=source.pix[((h-sh)/2+y*sh/H)*w+(w-sw)/2+x*sw/W];
            row[x]=shade(INK,p,p>>24);
        }
        out.write((char*)row,sizeof row);
    }
    out.close();
    if(!out||rename(tmp.c_str(),wallfile)){unlink(tmp.c_str());runtime::hint("保存壁纸失败");return;}
    wallpaper=3;save();home();runtime::hint("已设置为桌面壁纸");
}
}
