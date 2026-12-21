// Read only HTTPS CDN media. Account cookies never go to this client.
struct Stream {
    static constexpr int chunk=384*1024;
    struct Block{int64_t start=-1;vector<uint8_t> data;};
    Block current,ahead,rx;
    mutex gate;condition_variable cv;thread fetch;
    int64_t pos=0,want=-1,total=-1,receivedStart=-1,receivedSize=-1,failed=-1;
    atomic<bool> halt{};
    CURL*easy=nullptr;AVIOContext*io=nullptr;
    vector<string> urls;
    ~Stream(){
        {lock_guard<mutex> l(gate);halt=true;}cv.notify_all();if(fetch.joinable())fetch.join();
        if(easy)curl_easy_cleanup(easy);if(io){av_freep(&io->buffer);avio_context_free(&io);}
    }
    static size_t write(char*p,size_t a,size_t b,void*v){
        auto&t=*(Stream*)v;size_t n=a*b;
        if(finish||t.halt||n>chunk-t.rx.data.size())return 0;
        t.rx.data.insert(t.rx.data.end(),p,p+n);return n;
    }
    static int progress(void*p,curl_off_t,curl_off_t,curl_off_t,curl_off_t){return finish||((Stream*)p)->halt?1:0;}
    static size_t header(char*p,size_t a,size_t b,void*v){
        auto&t=*(Stream*)v;
        size_t n=a*b;
        if(n>=5&&!strncasecmp(p,"HTTP/",5)){t.rx.data.clear();t.receivedSize=t.receivedStart=-1;}
        if(n>16&&!strncasecmp(p,"content-range:",14)){
            long long first,last,size;
            if(sscanf(string(p,n).c_str()+14," bytes %lld-%lld/%lld",&first,&last,&size)==3){
                t.receivedStart=first;t.receivedSize=size;
            }
        }
        return n;
    }
    bool download(int64_t off){
        auto range=to_string(off)+"-"+to_string(off+chunk-1);
        curl_easy_setopt(easy,CURLOPT_RANGE,range.c_str());
        for(int i=0;i<3&&!finish&&!halt;i++){
            rx.data.clear();receivedSize=receivedStart=-1;
            curl_easy_setopt(easy,CURLOPT_URL,urls[i%urls.size()].c_str());
            auto err=curl_easy_perform(easy);long code=0;curl_easy_getinfo(easy,CURLINFO_RESPONSE_CODE,&code);
            if(!err&&code==206&&receivedStart==off&&receivedSize>off&&
               (int64_t)rx.data.size()==min<int64_t>(chunk,receivedSize-off)){rx.start=off;return true;}
            if(finish||halt)return false;
            fprintf(stderr,"CDN range: curl=%d http=%ld bytes=%zu\n",int(err),code,rx.data.size());
            if(code==401||code==403||code==451)break;
            usleep(120000);
        }
        return false;
    }
    void loop(){
        unique_lock<mutex> lk(gate);
        while(!halt&&!finish){
            cv.wait(lk,[this]{return halt||want>=0;});if(halt||finish)return;
            auto off=want;lk.unlock();bool ok=download(off);lk.lock();
            if(want!=off)continue;
            want=-1;
            if(ok&&(total<0||total==receivedSize)){total=receivedSize;swap(rx,ahead);failed=-1;}
            else failed=off;
            cv.notify_all();
        }
    }
    static int read(void*v,uint8_t*out,int len){
        auto&t=*(Stream*)v;unique_lock<mutex> lk(t.gate);
        int64_t offset=t.pos/chunk*chunk;
        if(t.total>=0&&t.pos>=t.total)return AVERROR_EOF;
        if(offset!=t.current.start){
            if(t.ahead.start!=offset){t.want=offset;t.cv.notify_all();}
            while(t.ahead.start!=offset){
                if(finish||t.halt)return AVERROR_EXIT;
                if(t.failed==offset)return AVERROR(EIO);
                t.cv.wait_for(lk,chrono::milliseconds(80));
            }
            swap(t.current,t.ahead);
            auto next=offset+chunk;
            if(next<t.total&&next!=t.ahead.start){t.want=next;t.cv.notify_all();}
        }
        size_t i=t.pos-offset;if(i>=t.current.data.size())return AVERROR_EOF;
        len=min(len,int(t.current.data.size()-i));memcpy(out,t.current.data.data()+i,len);t.pos+=len;return len;
    }
    static int64_t seek(void*v,int64_t off,int wh){
        auto&t=*(Stream*)v;lock_guard<mutex> lk(t.gate);
        wh&=~AVSEEK_FORCE;if(wh==AVSEEK_SIZE)return t.total;
        if(wh==SEEK_CUR)off+=t.pos;else if(wh==SEEK_END)off+=t.total;else if(wh!=SEEK_SET)return -1;
        if(off<0||(t.total>=0&&off>t.total))return -1;t.pos=off;return off;
    }
    bool attach(AVFormatContext*ic,const string&url){
        for(size_t a=0;a<url.size()&&urls.size()<3;){
            size_t end=url.find('\n',a);string u=url.substr(a,end-a);a=end==string::npos?url.size():end+1;
            if(u.rfind("https://",0)!=0)continue;
            auto host=u.substr(8,u.find('/',8)-8);auto port=host.find(':');
            if(port!=string::npos){
                if(host.substr(port)!=":443"&&host.substr(port)!=":4483"&&host.substr(port)!=":8082")continue;
                host.resize(port);
            }
            if(host.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyz.-")!=string::npos)continue;
            for(string suffix:{".bilivideo.com",".bilivideo.cn"})if(host.size()>suffix.size()&&host.compare(host.size()-suffix.size(),suffix.size(),suffix)==0)urls.push_back(u);
        }
        stable_sort(urls.begin(),urls.end(),[](const string&a,const string&b){return (a.find(".bilivideo.com/")!=string::npos)>(b.find(".bilivideo.com/")!=string::npos);});
        if(urls.empty()){say("不支持该视频分发地址");return false;}
        easy=curl_easy_init();if(!easy)return false;
        curl_easy_setopt(easy,CURLOPT_XFERINFODATA,this);curl_easy_setopt(easy,CURLOPT_NOSIGNAL,1L);
        curl_easy_setopt(easy,CURLOPT_FOLLOWLOCATION,1L);curl_easy_setopt(easy,CURLOPT_MAXREDIRS,4L);
#if LIBCURL_VERSION_NUM >= 0x075500
        curl_easy_setopt(easy,CURLOPT_REDIR_PROTOCOLS_STR,"https");
#else
        curl_easy_setopt(easy,CURLOPT_REDIR_PROTOCOLS,CURLPROTO_HTTPS);
#endif
        curl_easy_setopt(easy,CURLOPT_CAINFO,"/usr/share/glass/web-ca.pem");
        curl_easy_setopt(easy,CURLOPT_REFERER,"https://www.bilibili.com/");
        curl_easy_setopt(easy,CURLOPT_USERAGENT,"Mozilla/5.0");
        curl_easy_setopt(easy,CURLOPT_CONNECTTIMEOUT_MS,4000L);
        curl_easy_setopt(easy,CURLOPT_TIMEOUT_MS,10000L);
        curl_easy_setopt(easy,CURLOPT_XFERINFOFUNCTION,progress);curl_easy_setopt(easy,CURLOPT_NOPROGRESS,0L);
        curl_easy_setopt(easy,CURLOPT_WRITEFUNCTION,write);curl_easy_setopt(easy,CURLOPT_WRITEDATA,this);
        curl_easy_setopt(easy,CURLOPT_HEADERFUNCTION,header);curl_easy_setopt(easy,CURLOPT_HEADERDATA,this);
        auto buf=(uint8_t*)av_malloc(32768);if(!buf)return false;
        io=avio_alloc_context(buf,32768,0,this,read,nullptr,seek);
        if(!io){av_free(buf);return false;}ic->pb=io;ic->flags|=AVFMT_FLAG_CUSTOM_IO;
        fetch=thread([this]{loop();});
        return true;
    }
};
