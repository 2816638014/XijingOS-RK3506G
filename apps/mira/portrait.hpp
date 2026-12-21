#pragma once
#include <turbojpeg.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>
#include <mutex>
#include <thread>
#include <condition_variable>
#include <array>
#include <chrono>

class Portrait {
    struct Tile{uint16_t x,y,w,h;uint32_t bytes;};
    struct Piece{Tile t; unsigned char *jpg;};
    unsigned char* file=nullptr;
    std::vector<unsigned char> external,pet;
    static bool readAsset(int fd,std::vector<unsigned char>& data,size_t count){
        data.resize(count);
        size_t pos=0;
        while(pos<count){
            auto bytes=read(fd,data.data()+pos,count-pos);
            if(bytes<=0)return false;
            pos+=bytes;
        }
        return true;
    }
    size_t size=0;
    tjhandle decoder=nullptr;
    std::vector<Piece> pieces;
    static constexpr int N=180;
    int last=-1;
    struct Slot {std::vector<uint32_t> data;int pose=-1;};
    std::array<Slot,3> slots;
    std::mutex mutex;
    std::condition_variable wake;
    std::thread *worker=nullptr;
    bool quit=false,running=false;
    int want=-1;
    bool patch(int i,tjhandle handle,uint32_t* dst){
        auto p=pieces[i];auto t=p.t;
        int w,h,ss,cs;
        if(tjDecompressHeader3(handle,p.jpg,t.bytes,&w,&h,&ss,&cs)||w!=t.w||h!=t.h)return false;
        return tjDecompress2(handle,p.jpg,t.bytes,(unsigned char*)(dst+t.y*480+t.x),w,480*4,h,TJPF_BGRA,TJFLAG_FASTDCT|TJFLAG_FASTUPSAMPLE)==0;
    }
    // The worker owns one TurboJPEG context. Published slots are immutable
    // until invalidated under the same lock used by the UI to copy a frame.
    void prepare(tjhandle handle){
        std::unique_lock<std::mutex> lk(mutex);
        while(!quit){
            int next=-1;
            if(running&&want>=0)for(int k=0;k<3;++k){
                int p=want<N?(want+k)%N:want+(k==1?1:k==2?-1:0);
                if(want>=N&&(p<N||p>=N+25))continue;
                if(slots[p%3].pose!=p){next=p;break;}
            }
            if(next<0){wake.wait(lk);continue;}
            auto& slot=slots[next%3];slot.pose=-1;
            lk.unlock();
            bool ok=patch(next<N?next*7:N*7+next-N,handle,slot.data.data());
            lk.lock();
            if(ok)slot.pose=next;
            else wake.wait_for(lk,std::chrono::milliseconds(60));
        }
        tjDestroy(handle);
    }
public:
    static constexpr int poses=N;
    std::vector<uint32_t> pixels;
    ~Portrait(){clear();}
    void enable(bool active){
        std::lock_guard<std::mutex> g(mutex);
        if(active==running)return;
        running=active;want=-1;wake.notify_one();
    }
    void clear(){
        if(worker){
            {std::lock_guard<std::mutex> g(mutex);quit=true;wake.notify_one();}
            worker->join();delete worker;worker=nullptr;
        }
        for(auto&s:slots){s.pose=-1;std::vector<uint32_t>().swap(s.data);}
        quit=running=false;want=-1;
        if(decoder)tjDestroy(decoder);
        if(file&&external.empty())munmap(file,size);
        std::vector<unsigned char>().swap(external);
        std::vector<unsigned char>().swap(pet);
        decoder=nullptr;file=nullptr;last=-1;
        pieces.clear();std::vector<uint32_t>().swap(pixels);
    }
    bool openRig(const std::string& name,bool removable=false){
        clear();
        int fd=open(name.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return false;
        struct stat st{};
        if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<8||st.st_size>(removable?15000000:10000000)){close(fd);return false;}
        size=st.st_size;
        if(removable){
            bool ok=readAsset(fd,external,size);close(fd);
            if(!ok)return false;
            file=external.data();
        }else{
            auto buf=mmap(nullptr,size,PROT_READ,MAP_PRIVATE,fd,0);close(fd);
            if(buf==MAP_FAILED)return false;
            file=(unsigned char*)buf;
        }
        uint32_t n;memcpy(&n,file+4,4);
        if(memcmp(file,"YCH1",4)||n!=N)return false;
        size_t off=8;
        for(unsigned i=0;i<n*7;i++){
            Tile t;
            if(off+sizeof(t)>size)return false;
            memcpy(&t,file+off,sizeof(t));off+=sizeof(t);
            if(t.bytes>size-off||!t.w||!t.h||t.x+t.w>480||t.y+t.h>440||
               (!(i%7)&&(t.w!=480||t.h!=440)))return false;
            pieces.push_back({t,file+off});off+=t.bytes;
        }
        if(off!=size)return false;
        std::string extra=name.substr(0,name.find_last_of('/')+1)+"pet.bin";
        fd=open(extra.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
        if(fd<0)return false;
        bool loaded=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_size>100&&st.st_size<=2000000&&readAsset(fd,pet,st.st_size);
        close(fd);if(!loaded)return false;
        off=0;
        for(int i=0;i<25;++i){
            if(off+4>pet.size())return false;
            uint32_t count;memcpy(&count,pet.data()+off,4);off+=4;
            if(!count||count>pet.size()-off)return false;
            pieces.push_back({{0,0,480,440,count},pet.data()+off});off+=count;
        }
        if(off!=pet.size())return false;
        decoder=tjInitDecompress();pixels.resize(480*440);
        if(removable&&decoder)for(auto&p:pieces){
            int w,h,ss,cs;
            if(tjDecompressHeader3(decoder,p.jpg,p.t.bytes,&w,&h,&ss,&cs)||w!=p.t.w||h!=p.t.h)return false;
        }
        if(!decoder||!patch(0,decoder,pixels.data()))return false;
        for(auto&s:slots)s.data.resize(pixels.size());
        slots[0].data=pixels;slots[0].pose=0;
        running=true;want=0;last=0;
        auto handle=tjInitDecompress();
        if(!handle)return false;
        try{worker=new std::thread(&Portrait::prepare,this,handle);}
        catch(...){tjDestroy(handle);return false;}
        return true;
    }
    bool petPose(int frame){
        if(frame<0||frame>=25||!decoder)return false;
        std::lock_guard<std::mutex> g(mutex);
        int p=N+frame;
        if(!running||last==p*15)return false;
        if(want!=p){want=p;wake.notify_one();}
        auto&s=slots[p%3];if(s.pose!=p)return false;
        memcpy(pixels.data(),s.data.data(),pixels.size()*4);
        last=p*15;return true;
    }
    bool paint(int pose,int eye,int mouth){
        int key=pose*15+eye*5+mouth;
        if(pose<0||pose>=N||eye<0||eye>2||mouth<0||mouth>4||!decoder)return false;
        {
            std::lock_guard<std::mutex> g(mutex);
            if(!running)return false;
            if(want!=pose){want=pose;wake.notify_one();}
            auto&s=slots[pose%3];
            if(last==key||s.pose!=pose)return false;
            memcpy(pixels.data(),s.data.data(),pixels.size()*4);
        }
        if(eye&&!patch(pose*7+eye,decoder,pixels.data()))return false;
        if(mouth&&!patch(pose*7+2+mouth,decoder,pixels.data()))return false;
        last=key;return true;
    }
};
