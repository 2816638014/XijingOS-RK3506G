/* Read-only two-byte register transactions for the CW2217BAAD at 0x64.
 * Linux owns timing, pins and bus lock. This file never selects an arbitrary
 * device, never sends a register payload and never programs a profile.
 * Register sequence follows i2c-rk3x.c (RK3506). */
#define I2C(o) (*(volatile uint32_t *)(0xff060000u+(o)))
#define SAMPLE_REQ (*(volatile uint32_t *)0xff291008u)
#define SAMPLE_REP (*(volatile uint32_t *)0xff291018u)

static uint32_t wait_ipd(uint32_t bits){
    for(unsigned i=0;i<50000;i++){
        uint32_t v=I2C(0x1c);
        if(v&bits)return v;
    }
    return 0;
}
static int word(unsigned reg){
    uint32_t con=I2C(0),tune=con&0xff00u;
    uint32_t autostop=((con>>16)&511)>=5;
    uint32_t old=autostop?I2C(0x228):0;
    uint32_t status,data=0;
    if(I2C(0x18)!=0 || (con&0x18))return -1;
    I2C(0x1c)=0xff;
    I2C(8)=0x010000c8u;
    I2C(12)=0x01000000u|reg;
    if(autostop)I2C(0x228)=7;
    I2C(0)=tune|0x4b;
    I2C(0)=tune|0x6b;
    I2C(0x14)=2;
    status=wait_ipd(autostop?0x20:0x48);
    if(status && !(status&0x40))data=I2C(0x200);
    if(!(status&0x20)){
        I2C(0x1c)=0xff;
        I2C(0)=tune|0x73;
        if(!wait_ipd(0x20))status=0;
    }
    I2C(0)=tune;
    I2C(0x1c)=0xff;
    if(autostop)I2C(0x228)=old;
    if(!status||(status&0x40))return -1;
    return ((data&255)<<8)|((data>>8)&255);
}
static void sample(void){
    uint32_t cmd=SAMPLE_REQ;
    if(!cmd||cmd==LOCAL[4])return;
    LOCAL[4]=cmd;
    if((cmd>>16)!=0x4732)return;
    int v=word(2);
    int a=(v>=5760&&v<=17600)?word(14):-1;
    uint32_t pair=a<0?0x80000000u:0x80000000u|((uint32_t)v<<16)|(uint32_t)a;
    unsigned level=warning(pair,LOCAL[9]);
    if(level!=INVALID)LOCAL[9]=level;
    ALERT=(ALERT&0x40000000u)|((cmd&65535u)<<8)|level;
    __asm volatile("dmb" ::: "memory");
    SAMPLE_REP=pair;
}
