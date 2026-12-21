namespace inbox {
void removeAt(int i){
    if(unread||items.empty()||i>=int(items.size()))return;
    removed=items;
    restoreOffset=strip.active()?strip.position():0;
    if(i<0)items.clear();
    else items.erase(items.begin()+i);
    if(qa)fprintf(stderr,"inbox remove index=%d left=%zu\n",i,items.size());
    render();
}
void undo(){
    if(removed.empty())return;
    items.swap(removed);removed.clear();
    if(qa)fprintf(stderr,"inbox undo count=%zu\n",items.size());
    render();
}
bool swipeRow(int sx,int sy,int dx,int dy,bool down){
    if(sx<36||sx>443||sy<274||sy>=782||!strip.active()||unread)return false;
    int p=sy-274+strip.position();
    if(p%111>=100||p/111>=int(items.size()))return false;
    if(dx>=-22||abs(dy)>35)return false;
    if(down)change(help,dx< -74?"松开移除这条通知":"继续向左滑动");
    else if(dx< -74)removeAt(p/111);
    return true;
}
void draw(){
    if(unread){removed.clear();restoreOffset=0;}
    unread=0;
    heading("通知中心");
    if(!items.empty())pill(367,64,92,51,"清空",[]{removeAt(-1);});
    style::card(20,144,440,108,32);
    label(43,151,270,47,"本次运行  ·  "+to_string(items.size())+" 条",22,WHITE,0);
    if(!removed.empty())pill(331,157,108,50,"撤销",undo,BLUE,202);
    help=label(43,204,387,36,items.empty()?(removed.empty()?"消息在桌面重启时清空":"离开通知中心后无法撤销"):hint,17,SOFT,0);
    if(items.empty()){
        icon(240,435,"timer",66);
        label(0,482,480,54,"暂无新通知",23);
        label(18,539,444,36,"计时、录音和文件操作结果会显示在这里",17,SOFT);
        return;
    }
    auto data=make_shared<deque<Note>>(items);
    strip.init(root,274,520,111,data->size(),restoreOffset);
    strip.build=[data](Obj row,int i){
        auto&e=(*data)[i];
        frost(block(20,0,440,100,26,WHITE,style::opacity()/3,row));
        block(36,21,54,54,18,e.tint,210,row);icon(63,48,e.image,36,row);
        label(105,9,196,42,e.title,21,WHITE,0,row);
        label(291,11,90,38,e.when,-17,SOFT,2,row);
        label(105,50,284,39,e.body,17,SOFT,0,row);
        icon(421,50,"cancel",32,row);
    };
    strip.hit=[](int x,int y){
        if(!unread&&x>=390&&x<=460&&y>=0&&y%111<100&&y/111<int(items.size())){
            removeAt(y/111);
        }
    };
    strip.paint();
}
}
