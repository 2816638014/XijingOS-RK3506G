// Only use snapshots from the current boot and a live meter. Supercap
// mode and older base images retain their original power_supply interface.
namespace battery {
struct Sample {
    int percent=-1,uah=-1,usable=-1,full=0,reserve=0;
    string text()const{return percent<0?"":to_string(percent);}
};
Sample sample(){
    Sample s;
    long long at=0;
    auto data=read1("/run/g2-soc");
    if(sscanf(data.c_str(),"V2 %lld %d %d %d %d %d",&at,&s.percent,&s.uah,&s.usable,&s.full,&s.reserve)==6 &&
       at>=0 && at<=nowms()+100 && nowms()-at<4500 && s.percent>=0 && s.percent<=100 &&
       s.usable>0 && s.usable<=5000000 && s.uah>=0 && s.uah<=s.usable &&
       (s.full==0 || s.full==1) && (s.reserve==0 || s.reserve==1)){
        return s;
    }
    s=Sample{};
    auto raw=read1(BAT+"capacity");
    if(!raw.empty())s.percent=clamp(atoi(raw.c_str()),0,100);
    return s;
}
string state(const Sample &s){
    string status=read1(BAT+"status");
    return s.full && status!="Discharging"?"Full":status;
}
}
