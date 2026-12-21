/* Bus M0 timer and bounded I2C2 handoff. No external IRQ, pin or DDR use. */
#include <stdint.h>
/* MBOX0 is idle, in data-trigger mode. Only access non-trigger CMD. */
#define REQ (*(volatile uint32_t *)0xff290008u)
#define REP (*(volatile uint32_t *)0xff290018u)
#define LOCAL ((volatile uint32_t *)0x800u)
#define SYSTICK ((volatile uint32_t *)0xe000e010u)
#include "keys.h"
#include "alert.h"
#define ALERT (*(volatile uint32_t *)0xff293018u)
#include "gauge.h"
static void fail(void){
    REP=0x45525221;
    for(;;)__asm volatile("wfi");
}
static void tick(void){
    uint32_t now=++LOCAL[0],req=REQ;
    if(req!=LOCAL[1]){
        LOCAL[1]=req;
        LOCAL[2]=now+(req&0xffffffu);
        LOCAL[3]=0;
    }
    if(req && (int32_t)(now-LOCAL[2])>=0)LOCAL[3]=0x40000000u;
    REP=0x80000000u|LOCAL[3]|(req&0x3f000000u)|(now&0x00ffffffu);
    scan_keys();
    sample();
}
void start(void){
    for(unsigned i=0;i<12;i++)LOCAL[i]=0;
    ALERT=check_warning()?0x40000003u:0x00000003u;
    REP=0x80000000u;
    SYSTICK[0]=0;
    SYSTICK[1]=600000-1; /* 24 MHz STCLK / 40 */
    SYSTICK[2]=0;
    SYSTICK[0]=3;
    __asm volatile("cpsie i");
    for(;;)__asm volatile("wfi");
}
typedef void (*handler)(void);
__attribute__((section(".vectors"),used))
const handler vectors[48] = {
    [0]=(handler)0x1000,[1]=start,[2 ... 14]=fail,[15]=tick,[16 ... 47]=fail
};
