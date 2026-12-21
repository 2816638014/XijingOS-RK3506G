extern bool asleep;
namespace songs {
bool pendingDraw=false;
// Keep the playing folder independent of the library currently on screen.
vector<Entry> queue;
int pos=0;
const string pref="/userdata/.glass-music-mode";
const char* modes[]={"顺序播放","列表循环","单曲循环","随机播放","播完停止"};
int mode=clamp(atoi(read1(pref).c_str()),0,4);
bool valid(){return pos>=0&&pos<int(queue.size())&&queue[pos].path==track;}
void collect(const string&start){
    queue.clear();pos=0;
    for(auto&e:files)if(e.kind==MUSIC&&e.path.find("/Recordings/")==string::npos){
        if(e.path==start)pos=queue.size();
        queue.push_back(e);
    }
    if(!queue.empty())track=queue[pos].path;
}
void restoreList(){
    files=queue;indices.clear();
    for(int i=0;i<(int)files.size();++i)indices.push_back(i);
    kind=MUSIC;selected=pos;offset=pos*81;
}
void showList(){if(!queue.empty()){restoreList();openPage(LIB);}else library(MUSIC);}
void advance(int delta,bool automatic=false){
    int n=queue.size();
    if(!n||!mounted())return;
    if(automatic&&(mode==4||(mode==0&&pos==n-1))){
        inbox::post(titles[MUSIC],mode==4?"已按设置停止播放":"播放列表已播完","music");
        return;
    }
    int next=pos;
    if(mode==3&&delta>0&&n>1){
        static minstd_rand generator((unsigned)nowms());
        next=(pos+uniform_int_distribution<int>(1,n-1)(generator))%n;
    }
    else if(!automatic||mode!=2)next=(pos+delta+n)%n;
    if(!exists(queue[next].path)){inbox::post(titles[MUSIC],"找不到下一首，请重新选择歌曲","music");return;}
    pos=next;track=queue[pos].path;
    runtime::stop();av::speed=100;av::start(track,false);
    if(qa)fprintf(stderr,"music advance index=%d total=%d mode=%d auto=%d\n",pos,n,mode,automatic);
    if(page==PLAY||(page==PANEL&&under==PLAY)||(page==INBOX&&under==PLAY)){
        restoreList();
        if(page==PLAY){
            if(asleep)pendingDraw=true;else render();
        }
    }
    change(trackText,titleof(track));
}
void tick(){
    if(!asleep&&pendingDraw){pendingDraw=false;if(page==PLAY)render();}
    if(av::active||!av::endedAudio.exchange(false)||!valid()||av::path!=track)return;
    if(!playingMovie&&!av::recording)advance(1,true);
}
void cycle(){
    mode=(mode+1)%5;write1(pref,to_string(mode));render();
    if(qa)fprintf(stderr,"music mode=%d\n",mode);
}
}
void playTrack(bool next){
    remember("@3");
    if(!songs::valid())songs::collect(track);
    if(!songs::valid()){library(MUSIC);return;}
    songs::advance(next?1:0);
}
