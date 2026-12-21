namespace inbox {
struct Note {string title,body,image,when;int tint;};
deque<Note> items,removed;
int restoreOffset=0;
Obj help=nullptr;
constexpr auto hint="左滑或点叉号移除，从屏幕边缘滑动返回";
int unread=0;
Obj dot=nullptr;
void post(string title,string body,string image,int tint=0x57acff){
    time_t t=time(nullptr);tm local{};char stamp[16]="--:--";
    if(localtime_r(&t,&local)&&local.tm_year>=124)strftime(stamp,sizeof(stamp),"%H:%M",&local);
    removed.clear();
    if(items.size()==24)items.pop_back();
    items.push_front({title,body,image,stamp,tint});
    unread=min(24,unread+1);
    if(dot)lv_obj_remove_flag(dot,LV_OBJ_FLAG_HIDDEN);
    if(qa)fprintf(stderr,"inbox post count=%zu\n",items.size());
}
void draw();
}
