namespace indicator {
constexpr auto disabled="/userdata/.glass-rgb-disabled";
bool owned=false;
int writeColor(unsigned c){
    int fd=open("/sys/bus/spi/devices/spi0.0/rgb",O_WRONLY|O_CLOEXEC);
    if(fd<0)return -1;
    char s[10];int n=snprintf(s,sizeof s,"%06X\n",c&0xffffff);
    bool ok=write(fd,s,n)==n;close(fd);
    if(ok)owned=c!=0;
    return ok?0:-1;
}
void release(){if(owned)writeColor(0);}
int color(uint32_t c){
    if(c>0xffffff)return -1;
    if(c&&exists(disabled))return -2;
    return writeColor(c);
}
void toggle(){
    if(exists(disabled))unlink(disabled);
    else{write1(disabled,"1");writeColor(0);}
    render();
}
void control(){
    bool off=exists(disabled);
    block(42,509,61,61,22,off?0x52627c:0x41898e);
    icon(72,540,"light",42);
    label(120,498,228,48,"禁用指示灯",22,WHITE,0);
    label(120,546,318,45,off?"已禁止应用点亮灯珠":"允许应用控制 WS2812B",17,SOFT,0);
    block(369,514,62,34,17,off?BLUE:0x53617a);
    block(off?401:373,518,26,26,13,WHITE);
    action(22,481,436,136,toggle);
}
}
