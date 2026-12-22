#include "common.hpp"
#include "wlan.hpp"
#include <wpa_ctrl.h>
#include <openssl/evp.h>
#include <sstream>
#include <fstream>
#include <set>
#include <ifaddrs.h>
#include <arpa/inet.h>
namespace wifi {
vector<Access> list;
string report;
static string connecting,prior,config;
static bool added;
static int64_t due,deadline;
static string req(const string&cmd){
    auto*p=wpa_ctrl_open("/var/run/wpa_supplicant/wlan0");if(!p)return "";
    char buf[24576];size_t len=sizeof buf;
    int ret=wpa_ctrl_request(p,cmd.data(),cmd.size(),buf,&len,nullptr);
    wpa_ctrl_close(p);if(ret<0)return "";
    while(len&&buf[len-1]=='\n')--len;
    return string(buf,len);
}
static string field(const string&status,string key){
    istringstream in(status);string s;
    while(getline(in,s))if(s.rfind(key+"=",0)==0)return s.substr(key.size()+1);
    return "";
}
static string hexstr(const string&s){
    const char*a="0123456789abcdef";string out;
    for(unsigned char c:s){out+=a[c>>4];out+=a[c&15];}return out;
}
static string unesc(const string&s){
    string out;
    for(size_t i=0;i<s.size();i++){
        if(s[i]=='\\'&&i+1<s.size()){
            if(s[i+1]=='x'&&i+3<s.size()){out+=char(strtol(s.substr(i+2,2).c_str(),nullptr,16));i+=3;}
            else out+=s[++i];
        }else out+=s[i];
    }return out;
}
string current(){return unesc(field(req("STATUS"),"ssid"));}
bool keepAwake=read1("/userdata/.glass-wifi-awake")=="1";
bool disconnectIdle=!keepAwake&&read1("/userdata/.glass-wifi-standby")!="keep";
int64_t lastTraffic=0;
string linkInfo(){
    auto s=req("STATUS");
    if(field(s,"wpa_state")!="COMPLETED")return "选择下方网络连接";
    int f=atoi(field(s,"freq").c_str());
    string desc=f>4000?"5 GHz":f?"2.4 GHz":"已连接";
    ifaddrs* addrs=nullptr;
    if(!getifaddrs(&addrs)){
        for(auto a=addrs;a;a=a->ifa_next){
            if(!a->ifa_addr||a->ifa_addr->sa_family!=AF_INET||strcmp(a->ifa_name,"wlan0"))continue;
            desc+="   ·   ";desc+=inet_ntoa(((sockaddr_in*)a->ifa_addr)->sin_addr);break;
        }
        freeifaddrs(addrs);
    }
    return desc;
}
static void refresh(){
    map<string,string> known;list.clear();
    string l;istringstream ids(req("LIST_NETWORKS"));getline(ids,l);
    while(getline(ids,l)){istringstream in(l);string id,name;getline(in,id,'\t');getline(in,name,'\t');known[unesc(name)]=id;}
    set<string> seen;istringstream scan(req("SCAN_RESULTS"));getline(scan,l);
    while(getline(scan,l)){
        istringstream in(l);string v,f,r,flags,name;
        getline(in,v,'\t');getline(in,f,'\t');getline(in,r,'\t');getline(in,flags,'\t');getline(in,name);
        name=unesc(name);
        if(name.empty()||name.size()>32||name.find('\0')!=string::npos||!seen.insert(name).second)continue;
        int security=flags.find("PSK")!=string::npos?1:flags=="[ESS]"||flags=="[WPS][ESS]"?0:2;
        list.push_back({name,known[name],atoi(f.c_str()),atoi(r.c_str()),security});
    }
    stable_sort(list.begin(),list.end(),[](auto&a,auto&b){return a.db>b.db;});
}
static bool persist(){
    const char*path=qa&&exists("/run/glass.testwifi")?"/run/glass.testwifi":"/etc/wpa_supplicant.conf";
    ifstream in(path);if(!in)return false;
    string old((istreambuf_iterator<char>(in)),{});if(old.empty()||old.size()>131072||in.bad())return false;
    char tmp[]="/etc/.glass-wpa-XXXXXX";if(path[1]=='r')memcpy(tmp,"/run",4);
    int fd=mkstemp(tmp);if(fd<0)return false;
    old+=config;
    bool ok=write(fd,old.data(),old.size())==(ssize_t)old.size()&&!fsync(fd);
    if(close(fd)||!ok||rename(tmp,path)){unlink(tmp);return false;}return true;
}
bool busy(){return !connecting.empty();}
void scan(){
    if(exists("/userdata/.glass-wifi-off")){due=0;list.clear();report.clear();return;}
    if(busy())return;
    string r=req("SCAN");report=r.empty()?"请先开启 Wi-Fi":"正在扫描附近网络";
    due=nowms()+3200;refresh();
}
void cancel(){
    if(!busy())return;
    if(added)req("REMOVE_NETWORK "+connecting);
    if(!prior.empty())req("SELECT_NETWORK "+prior);
    req("ENABLE_NETWORK all");connecting.clear();config.clear();report="未连接，已恢复自动选择";
}
bool join(const Access&a,const string&key){
    if(exists("/userdata/.glass-wifi-off")){report="请先开启 Wi-Fi";return false;}
    if(busy())return false;
    if(!a.freq&&!(qa&&exists("/run/glass.testwifi"))){
        refresh();
        for(auto&e:list)if(a.name==e.name&&!e.id.empty()){report="此网络已保存，请从列表选择";return false;}
    }
    added=a.id.empty();prior=field(req("STATUS"),"id");
    if(added){
        string auth="key_mgmt NONE";
        if(a.security==1){
            if(key.size()<8||key.size()>63){report="密码需为 8–63 字节";return false;}
            unsigned char psk[32];
            if(!PKCS5_PBKDF2_HMAC_SHA1(key.data(),key.size(),(const unsigned char*)a.name.data(),a.name.size(),4096,32,psk))return false;
            auth="psk "+hexstr(string((char*)psk,32));
        }else if(a.security){report="暂不支持此认证方式";return false;}
        connecting=req("ADD_NETWORK");
        if(connecting.empty()||connecting.find_first_not_of("0123456789")!=string::npos){connecting.clear();report="无线接口不可用";return false;}
        string base="SET_NETWORK "+connecting+" ";
        if((!a.freq&&req(base+"scan_ssid 1")!="OK")||req(base+"ssid "+hexstr(a.name))!="OK"||req(base+auth)!="OK"){cancel();return false;}
        auth[auth.find(' ')]='=';
        config=string("\n# GlassDesk\nnetwork={\n")+(!a.freq?"    scan_ssid=1\n":"")+"    ssid="+hexstr(a.name)+"\n    "+auth+"\n}\n";
    }else connecting=a.id;
    if(req("SELECT_NETWORK "+connecting)!="OK"){cancel();report="无法连接";return false;}
    report="连接中…";deadline=nowms()+18000;due=nowms()+400;return true;
}
// A short burst exits Wi-Fi power save. Ignore isolated beacons and keepalives.
// All rates include both receive and transmit. Does not bring up a disabled NIC.
static void trafficPower(){
    static int64_t last=0,awakeUntil=0,verifyAt=0;
    static unsigned long long bytes=0,packets=0,txPackets=0;
    static unsigned index=0;
    static int applied=-1;
    auto now=nowms();
    if(now-last<400)return;
    auto dt=now-last;last=now;
    // A name lookup on a removed NIC can invoke the kernel module loader.
    if(read1("/sys/class/net/wlan0/operstate")!="up"){index=0;return;}
    unsigned idx=if_nametoindex("wlan0");
    if(!idx){index=0;return;}
    FILE*f=fopen("/proc/net/dev","re");
    if(!f){lastTraffic=now;return;}
    unsigned long long rx=0,tx=0,rp=0,tp=0;
    char line[512];bool seen=false;
    while(fgets(line,sizeof line,f))
        if(sscanf(line," wlan0: %llu %llu %*s %*s %*s %*s %*s %*s %llu %llu",&rx,&rp,&tx,&tp)==4){seen=true;break;}
    fclose(f);if(!seen){lastTraffic=now;return;}
    if(index!=idx||rx+tx<bytes||rp+tp<packets||tp<txPackets){
        index=idx;applied=-1;awakeUntil=now+3000;verifyAt=0;
    }else{
        auto bps=(rx+tx-bytes)*1000/dt,pps=(rp+tp-packets)*1000/dt;
        // Some networks delivers unsolicited broadcast bursts even when idle.
        // Count active requests and substantial downlink traffic separately.
        auto sent=tp-txPackets;
        if(bps>=32768 || (pps>=64 && bps>=16384) || sent>=3 ||
           (sent>=1 && bps>=8192) || (awakeUntil>now && (sent>=2 || bps>=20480))){
            awakeUntil=now+10000;lastTraffic=now;
        }
    }
    bytes=rx+tx;packets=rp+tp;txPackets=tp;
    int lease=open("/run/glass-net-live",O_WRONLY|O_CLOEXEC|O_NOFOLLOW);
    if(lease>=0){
        if(flock(lease,LOCK_EX|LOCK_NB)<0&&errno==EWOULDBLOCK){awakeUntil=now+10000;lastTraffic=now;}
        close(lease);
    }
    int want=(keepAwake||now<awakeUntil)?NL80211_PS_DISABLED:NL80211_PS_ENABLED;
    if(now<verifyAt&&(applied==want||applied<0))return;
    rkcloud::WifiLatency nl;
    int actual=nl.power(idx);
    if(actual>=0&&actual!=want&&nl.power(idx,want)==0)actual=nl.power(idx);
    applied=actual==want?want:-1;
    verifyAt=now+(applied<0?3000:15000);
}
bool poll(){
    trafficPower();
    if(!due||nowms()<due)return false;
    due=0;
    if(busy()){
        auto s=req("STATUS");
        if(field(s,"id")==connecting&&field(s,"wpa_state")=="COMPLETED"){
            report=(!added||persist())?"已连接":"已连接，配置保存失败";req("ENABLE_NETWORK all");connecting.clear();config.clear();
        }else if(nowms()>=deadline){cancel();report="连接超时，请检查密码和信号";}
        else {due=nowms()+650;return false;}
    }else report="可用网络";
    refresh();return true;
}
}
