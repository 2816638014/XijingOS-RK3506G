// Explicit local calibration mode. Do not sample coordinates outside the targets.
static bool testing=false;
static int step=0;
static int64_t allowAt=0;
static bool detailed=false,tracks=false,validation=false;
static int total=9;
static int gridX(int i){return validation?45+i%3*195:detailed?60+((i%5)*90):36+(i%3)*204;}
static int gridY(int i){return validation?140+i/3*287:detailed?91+((2*(i%5)+i/5)%5)*168:43+(i/3)*384;}
static Obj marker[5],counter;
static int64_t trackStart=0;
static bool released=false;
bool testFrame(const glass_point*pts,unsigned n){
    if(!tracks)return false;
    if(!trackStart&&n)trackStart=nowms();
    released=!n;
    static unsigned peak=0;
    peak=max(peak,n);
    for(int i=0;i<5;i++){
        if(i>=int(n))lv_obj_add_flag(marker[i],LV_OBJ_FLAG_HIDDEN);
        else{
            lv_obj_remove_flag(marker[i],LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_pos(marker[i],pts[i].x-27,pts[i].y-27);
        }
    }
    static int id=-1,zone=-1;
    static unsigned changes=0,frames=0;
    // Only log zone transitions, during the explicit two-band check.
    int next=n?pts[0].id:-1,band=n?(pts[0].y<370?0:pts[0].y>484?1:2):-1;
    if(id!=next||zone!=band){
        fprintf(stderr,"band t=%lld id=%d zone=%d previous_frames=%u n=%u\n",
                (long long)(nowms()-trackStart),next,band,frames,n);
        frames=0;
        if(id!=next&&id>=0&&next>=0)++changes;
        id=next;zone=band;
        auto msg="当前 "+to_string(n)+"    最多 "+to_string(peak)+"    切换 "+to_string(changes);
        lv_label_set_text(counter,msg.c_str());
    }
    ++frames;
    return true;
}
static void drawBands(){
    lv_obj_clean(root);
    lv_obj_set_style_bg_color(root,lv_color_hex(0x091727),0);
    label(0,25,480,60,"两指同时左右滑动  ·  10 秒",25,WHITE,1,root);
    for(int i=0;i<2;i++){
        int y=i?570:156;
        block(24,y,432,145,28,i?0x6c4930:0x125561,255,root);
        label(24,y+42,432,60,i?"下方手指":"上方手指",24,WHITE,1,root);
    }
    counter=label(0,388,480,62,"一指一条，同时往返",24,WHITE,1,root);
    label(0,768,480,44,"提示后抬手，再依次点十字",19,0xb4d5ff,1,root);
    for(auto&m:marker){
        m=block(0,0,54,54,27,0x4adfd5,200,root);
        lv_obj_add_flag(m,LV_OBJ_FLAG_HIDDEN);
    }
}
static void drawTarget(){
    lv_obj_clean(root);
    lv_obj_set_style_bg_color(root,lv_color_hex(0x091727),0);
    int y=gridY(step)>300&&gridY(step)<540?103:352;
    label(0,y,480,55,"触摸检查    "+to_string(step+1)+" / "+to_string(total),28,WHITE,1,root);
    label(0,y+58,480,48,"轻点圆心，每次抬手后再点下一处",19,0xb4d5ff,1,root);
    int x=gridX(step),cy=gridY(step);
    block(x-29,cy-29,59,59,30,0x4adfd5,255,root);
    block(x-27,cy-27,55,55,28,0x102b3b,255,root);
    block(x-19,cy-1,39,3,1,0xffffff,240,root);
    block(x-1,cy-19,3,39,1,0xffffff,240,root);
    block(x-5,cy-5,11,11,6,0x4adfd5,255,root);
    allowAt=nowms()+200;
}
bool testPoint(int x,int y,bool down){
    if(!testing)return false;
    static int a=0,b=0,n=0;
    if(quit||step>=total||nowms()<allowAt)return true;
    if(down){
        if(abs(x-gridX(step))<100&&abs(y-gridY(step))<128&&n<8){a+=x;b+=y;++n;}
    }else if(n){
        FILE*f=fopen("/run/glass-targets.txt",step?"a":"w");
        if(!f){quit=true;return true;}
        fprintf(f,"%d %d %d %d\n",gridX(step),gridY(step),(a+n/2)/n,(b+n/2)/n);fclose(f);
        a=b=n=0;
        if(++step==total)quit=true;else drawTarget();
    }
    return true;
}
static int checkPanel(bool map=false,bool check=false){
    validation=check;
    testing=true;detailed=tracks=map;total=map?15:9;
    if(map)drawBands();else drawTarget();
    auto end=nowms()+180000;
    while(!quit&&nowms()<end){
        inputs();
        if(tracks&&trackStart&&nowms()-trackStart>=10000){
            if(released){tracks=false;drawTarget();}
            else lv_label_set_text_static(counter,"请抬起双指");
        }
        lv_timer_handler();usleep(6000);
    }
    displayClose();return step==total?0:1;
}
