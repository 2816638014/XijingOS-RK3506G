// Included in settings. The journal lives in tmpfs for this boot only.
struct Event {
    string clock,title,detail;
    int tint;
};
string eventSource(const string&id){
    if(id=="-")return "系统桌面";
    if(id=="player")return "播放器";
    if(id=="panel")return "控制中心";
    if(id=="tasks")return "多任务";
    if(id=="keyboard")return "输入法";
    if(id.size()>96||id.empty()||id=="."||id==".."||
       id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789@._-")!=string::npos)
        return "应用";
    if(id[0]=='@'&&(id.size()!=2||id[1]<'0'||id[1]>'9'))return "应用";
    auto title=appTitle(id);return title.empty()?id:title;
}
void activity(){
    heading("运行记录");
    auto feed=make_shared<deque<Event>>();
    ifstream log(journal::path());
    string line;
    while(getline(log,line)){
        long long seconds;
        char key[24],name[97];int value;
        if(sscanf(line.c_str(),"%lld %23s %96s %d",&seconds,key,name,&value)!=4)continue;
        string k=key,title,detail=eventSource(name);
        int color=0x72dcca;
        if(k=="swipe")title="上滑回桌面";
        else if(k=="tap")title="轻点底条回桌面";
        else if(k=="side")title="侧滑回桌面";
        else if(k=="button")title="返回键回桌面";
        else if(k=="back")title="侧滑返回";
        else if(k=="power")title="电源键退出游戏";
        else if(k=="open"){title="启动应用";color=BLUE;}
        else if(k=="close")title="多任务手动关闭";
        else if(k=="clean")title="清理闲置应用";
        else if(k=="manage")title="应用管理手动关闭";
        else if(k=="auto")title="离开后自动释放";
        else if(k=="exit")title="应用请求退出";
        else if(k=="legacy"){title="兼容模式重启桌面";color=0xffc267;}
        else if(k=="failed"){title="应用加载失败";color=0xff7984;}
        else if(k=="pressure"||k=="test-pressure"){
            title=k=="pressure"?"内存不足，触发回收":"模拟低内存回收";color=0xffc267;
            detail+="    可用 "+to_string(value/1024)+" MiB";
        }else if(k=="process"){
            title="桌面进程异常退出";color=0xff7984;
            detail=string("退出码 ")+to_string(value);
            if(value==139)detail+="    可能发生段错误";
            if(value==137)detail+="    可能被强制终止";
            if(value==134)detail+="    可能主动中止";
        }else continue;
        time_t t=seconds;tm local{};char clock[20]="--:--:--";
        if(localtime_r(&t,&local)&&local.tm_year>=124)strftime(clock,sizeof(clock),"%H:%M:%S",&local);
        feed->push_front({clock,title,detail,color});
        if(feed->size()>80)feed->pop_back();
    }
    style::card(20,137,440,96,28);
    memlabel=label(42,145,295,43,memoryInfo(),20,WHITE,0);
    label(42,187,305,36,"本次开机  ·  最近 "+to_string(feed->size())+" 条",17,SOFT,0);
    pill(334,159,102,52,"刷新",render,BLUE,160);
    if(feed->empty())label(0,390,480,68,"还没有运行记录",22,SOFT);
    strip.init(root,251,544,91,feed->size(),0);
    strip.build=[feed](Obj row,int i){
        const auto&e=(*feed)[i];
        frost(block(20,0,440,81,24,WHITE,style::opacity()/3,row));
        block(40,19,10,10,5,e.tint,255,row);
        label(65,4,260,40,e.title,20,WHITE,0,row);
        label(323,6,112,36,e.clock,-17,SOFT,2,row);
        label(65,40,365,35,e.detail,17,SOFT,0,row);
    };
    strip.paint();
}
