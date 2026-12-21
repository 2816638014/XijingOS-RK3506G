/* Same ADC units as CW2217BAAD: 312.5 uV/LSB, 160 uA/LSB.
 * This path reports a warning only. Linux retains all shutdown decisions. */
enum { NORMAL, RESERVE, CRITICAL, INVALID };
static unsigned warning(unsigned pair,unsigned previous){
    int v=(int)((pair>>16)&32767);
    int current_raw=(int16_t)pair;
    if(v<5760 || v>17600 || current_raw<=-31250 || current_raw>=31250)return INVALID;
    if(current_raw<=-125 || v>11840)return NORMAL;
    if(current_raw>=125){
        if(v<=10880)return CRITICAL;
        if(v<=11360)return RESERVE;
    }
    return previous==RESERVE||previous==CRITICAL?RESERVE:NORMAL;
}
static int check_warning(void){
    volatile unsigned cutoff=10880u;
    volatile unsigned onset=125;
    return warning((cutoff<<16)|onset,0)==CRITICAL &&
           warning(((cutoff+1)<<16)|onset,0)==RESERVE &&
           warning((11360u<<16)|125,0)==RESERVE &&
           warning((11361u<<16)|125,0)==NORMAL &&
           warning((11500u<<16)|125,RESERVE)==RESERVE &&
           warning((11841u<<16)|125,RESERVE)==NORMAL &&
           warning((10500u<<16)|0xff83,CRITICAL)==NORMAL &&
           warning((10500u<<16)|124,0)==NORMAL &&
           warning(0x80000000u,0)==INVALID;
}
