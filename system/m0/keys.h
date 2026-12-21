/* The host holds the ADC clocks, reference, reset and MMIO lease while
 * KEY_REQ is set. MBOX2 is data-triggered. CMD publishes raw samples;
 * DATA rings the AP doorbell on the first valid scan and stable edges. */
#define KEY_REQ (*(volatile uint32_t *)0xff292008u)
#define KEY_RAW (*(volatile uint32_t *)0xff292018u)
#define KEY_EVT (*(volatile uint32_t *)0xff29201cu)
#define KEY_PENDING (*(volatile uint32_t *)0xff292014u)
#define ADC(o) (*(volatile uint32_t *)(0xff4e8000u+(o)))
#define ADC_APB_RESET (*(volatile uint32_t *)0xff9a0a4cu)
#define KEY_ENABLE 0x47324144u
static int convert(unsigned ch){
    /* Same write-mask and APB reset as BSP rockchip_saradc_start_v2.
     * Channel 1 is unreliable after switching inputs without a reset. */
    ADC_APB_RESET=0x00010001;
    __asm volatile("dsb" ::: "memory");
    for(unsigned i=0;i<900;i++)__asm volatile("nop");
    ADC_APB_RESET=0x00010000;
    __asm volatile("dsb" ::: "memory");
    ADC(0x0c)=12;
    ADC(0x04)=32;
    ADC(0x110)=1;
    ADC(0x104)=0x10001;
    ADC(0)=0x003f0030u|ch;
    unsigned done=0;
    for(unsigned i=0;i<15000;i++){
        if(ADC(0x110)&1u){done=1;break;}
    }
    ADC(0x110)=1;
    ADC(0x104)=0x10000;
    if(!done)return -1;
    return ADC(0x120+4*ch)&1023;
}
static void scan_keys(void){
    if(KEY_REQ!=KEY_ENABLE){
        if(LOCAL[5]){
            LOCAL[5]=LOCAL[6]=LOCAL[7]=LOCAL[8]=0;
            __asm volatile("dsb" ::: "memory");
            KEY_RAW=0;
        }
        return;
    }
    LOCAL[5]=1;
    uint32_t raw=0,now=0;
    for(unsigned i=0;i<3;i++){
        int v=convert(i);
        if(v<0){KEY_RAW=0x40000000u;return;}
        raw|=(uint32_t)v<<(10*i);
        /* Nominal pressed ~0,0,104; released ~1020. Schmitt gap. */
        if(v<((LOCAL[7]&(1u<<i))?680:360))now|=1u<<i;
    }
    KEY_RAW=0x80000000u|raw;
    if(now==LOCAL[6]&&(!LOCAL[8]||now!=LOCAL[7])&&!(KEY_PENDING&1)){
        LOCAL[7]=now;
        ++LOCAL[8];
        KEY_EVT=(LOCAL[8]<<8)|now;
    }
    LOCAL[6]=now;
}
