// SPDX-License-Identifier: GPL-2.0-only
/* RK3506G2 BUS M0 bring-up. No AMP partition, no GIC reassignment. */
#include <linux/module.h>
#include <linux/of.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/delay.h>
#include <linux/suspend.h>
#include <linux/mutex.h>
#include <linux/i2c.h>
#include <linux/of_address.h>
#include <linux/iopoll.h>
#include <linux/rockchip/rockchip_sip.h>
#include <dt-bindings/clock/rockchip,rk3506-cru.h>
#include "m0_blob.h"
#define RAM 0xfff84000UL
#define LEN 4096
#define MASK_CON 0xff90000cUL
static struct clk *bus,*tickclk,*pclk;
static void __iomem *sram,*mask;
static unsigned int initmask;
static bool acquired,claimed;
static u32 saved[LEN/4];
static bool run;
module_param(run,bool,0444);
static bool touched,clocked,started,notifier,active;
static DEFINE_MUTEX(access_lock);
#define MBOX0 0xff290000UL
#define REQ (mb+0x08)
#define REP (mb+0x18)
static void __iomem *mb;
static bool mb_acquired,mb_on,mapped;
static unsigned int seq;
#define ALERT (mb+0x3018)
#define KEYBOX (mb+0x2000)
#define BOX_SIZE 0x3020
void __iomem *g2_m0_keybox(void);
void __iomem *g2_m0_keybox(void)
{
    return READ_ONCE(active)?KEYBOX:NULL;
}
EXPORT_SYMBOL_GPL(g2_m0_keybox);
static int low_get(char *buf,const struct kernel_param *kp)
{
    int n=-ENODEV;
    mutex_lock(&access_lock);
    if(active){
        u32 v=readl(ALERT);
        n=scnprintf(buf,PAGE_SIZE,"selftest=%u ticket=%u level=%u\n",(v>>30)&1,(v>>8)&65535,v&3);
    }
    mutex_unlock(&access_lock);
    return n;
}
static const struct kernel_param_ops low_ops={.get=low_get};
module_param_cb(low_voltage,&low_ops,NULL,0400);
static bool idle_pair(void __iomem *base)
{
    return readl(base)==0x100 && readl(base+0x10)==0x100 && !readl(base+4) && !readl(base+0x14);
}
static bool idle_box(void){return idle_pair(mb)&&idle_pair(mb+0x1000)&&idle_pair(KEYBOX)&&idle_pair(mb+0x3000);}
#define SAMPLE_REQ (mb+0x1008)
#define SAMPLE_REP (mb+0x1018)
static u16 ticket;
static void hold_m0(void)
{
    if(started){
        writel(0x00060000|initmask,mask);
        readl(mask);
        udelay(50);
        clk_disable_unprepare(bus);
        started=false;
    }
}
/* The CW driver can keep serving sysfs normally. Serialize a single sample
 * against the entire Linux adapter, and keep its clocks enabled until ACK.
 * Never hand back an adapter to Linux with a late M0 request pending. */
static int sample_get(char *buf,const struct kernel_param *kp)
{
    struct i2c_adapter *ad;
    struct device_node *np,*child;
    struct clk *func,*apb;
    struct resource r;
    u32 reply,addr;
    int ret=-ENODEV;
    bool gauge=false;
    mutex_lock(&access_lock);
    if(!active)goto out;
    ad=i2c_get_adapter(2);
    if(!ad)goto out;
    np=ad->dev.of_node;
    if(!np||!of_device_is_compatible(np,"rockchip,rk3506-i2c")||
       of_address_to_resource(np,0,&r)||r.start!=0xff060000)goto put;
    for_each_available_child_of_node(np,child){
        if(!of_device_is_compatible(child,"rk3506g2,cw2217-storage")||
           of_property_read_u32(child,"reg",&addr)||addr!=0x64){
            of_node_put(child);
            goto put;
        }
        gauge=true;
    }
    if(!gauge)goto put;
    func=of_clk_get_by_name(np,"i2c");
    if(IS_ERR(func))goto put;
    apb=of_clk_get_by_name(np,"pclk");
    if(IS_ERR(apb))goto put_func;
    i2c_lock_bus(ad,I2C_LOCK_ROOT_ADAPTER);
    ret=clk_prepare_enable(func);
    if(ret)goto unlock;
    ret=clk_prepare_enable(apb);
    if(ret)goto func_off;
    writel(0,SAMPLE_REP);
    writel(0x47320000u|++ticket,SAMPLE_REQ);
    ret=readl_poll_timeout(SAMPLE_REP,reply,reply&BIT(31),1200,80000);
    if(ret){
        active=false;
        hold_m0();
        pr_err("g2-m0: sample timeout, M0 stopped\n");
    }else if(!(reply&0x7fff0000u))ret=-EIO;
    else ret=scnprintf(buf,PAGE_SIZE,"%u %d\n",((reply>>16)&0x7fff)*625/2,-(s16)reply*160);
    clk_disable_unprepare(apb);
func_off:
    clk_disable_unprepare(func);
unlock:
    i2c_unlock_bus(ad,I2C_LOCK_ROOT_ADAPTER);
    clk_put(apb);
put_func:
    clk_put(func);
put:
    i2c_put_adapter(ad);
out:
    mutex_unlock(&access_lock);
    return ret;
}
static const struct kernel_param_ops sample_ops={.get=sample_get};
module_param_cb(battery,&sample_ops,NULL,0400);
static int prevent_suspend(struct notifier_block *nb,unsigned long event,void *arg)
{
    return event==PM_SUSPEND_PREPARE||event==PM_HIBERNATION_PREPARE?NOTIFY_BAD:NOTIFY_DONE;
}
static struct notifier_block pm={.notifier_call=prevent_suspend};
static int status_get(char *buf,const struct kernel_param *kp)
{
    int n=-ENODEV;
    mutex_lock(&access_lock);
    if(active){
        u32 x=readl(REP);
        n=scnprintf(buf,PAGE_SIZE,"alive=%u ticks=%u req=%u ack=%u fired=%u\n",
            x>>31,x&0xffffff,seq,(x>>24)&63,(x>>30)&1);
    }
    mutex_unlock(&access_lock);
    return n;
}
static int alarm_set(const char *buf,const struct kernel_param *kp)
{
    unsigned int ticks;
    int ret=kstrtouint(buf,0,&ticks);
    if(ret||!ticks||ticks>2400)return -EINVAL;
    mutex_lock(&access_lock);
    if(!active)ret=-ENODEV;
    else if(seq!=((readl(REP)>>24)&63))ret=-EBUSY;
    else{
        seq=seq%63+1;
        writel((seq<<24)|ticks,REQ);
    }
    mutex_unlock(&access_lock);
    return ret;
}
static const struct kernel_param_ops status_ops={.get=status_get};
static const struct kernel_param_ops alarm_ops={.set=alarm_set};
module_param_cb(status,&status_ops,NULL,0400);
module_param_cb(alarm_ticks,&alarm_ops,NULL,0200);
static int inspect_ram(void)
{
    int i,changed=0,ptrs=0,branches=0,zero=0,ff=0,ones=0;
    for(i=0;i<LEN/4;i++){
        u32 x=readl(sram+i*4);
        saved[i]=x;
        ones+=hweight32(x);
        ptrs+=(x>=0xfff80000 && x<0xfff90000)||(x>=0xff000000&&x<0xffb00000);
        if(i>0&&i<48&&(x&1)&&x<0x8000)branches++;
        zero+=x==0;
        ff+=x==~0U;
    }
    msleep(1000);
    for(i=0;i<LEN/4;i++)changed+=saved[i]!=readl(sram+i*4);
    pr_info("g2-m0: changes=%d/1024 mmio=%d vectors=%d zeros=%d ff=%d ones=%d/32768 sp_valid=%d\n",
        changed,ptrs,branches,zero,ff,ones,saved[0]<=0x8000&&!(saved[0]&3));
    return changed||branches>=3||ptrs>=30?-EBUSY:0;
}
static int connect_hw(void)
{
    struct of_phandle_args arg={.args_count=1};
    if (!of_machine_is_compatible("rockchip,rk3506") || num_possible_cpus()!=3)
        return -ENODEV;
    arg.np=of_find_compatible_node(NULL,NULL,"rockchip,rk3506-cru");
    if (!arg.np) return -ENODEV;
    arg.args[0]=HCLK_M0;
    bus=of_clk_get_from_provider(&arg);
    arg.args[0]=STCLK_M0;
    tickclk=of_clk_get_from_provider(&arg);
    arg.args[0]=PCLK_MAILBOX;
    pclk=of_clk_get_from_provider(&arg);
    of_node_put(arg.np);
    if(IS_ERR_OR_NULL(pclk)||__clk_is_enabled(pclk))return -EBUSY;
    if (IS_ERR_OR_NULL(bus)||IS_ERR_OR_NULL(tickclk))return -ENODEV;
    if (__clk_is_enabled(bus)||__clk_is_enabled(tickclk)||
        clk_get_rate(tickclk)!=24000000)return -EBUSY;
    acquired=!!request_mem_region(RAM,LEN,"g2-m0-sram");
    if(!acquired)return -EBUSY;
    claimed=!!request_mem_region(MASK_CON,4,"g2-m0-mask");
    if(!claimed)return -EBUSY;
    sram=ioremap(RAM,LEN);
    mask=ioremap(MASK_CON,4);
    mb_acquired=!!request_mem_region(MBOX0,BOX_SIZE,"g2-m0-mailbox");
    if(!mb_acquired)return -EBUSY;
    mb=ioremap(MBOX0,BOX_SIZE);
    if(!sram||!mask||!mb)return -ENOMEM;
    if(clk_prepare_enable(pclk))return -EIO;
    mb_on=true;
    pr_info("g2-m0: mailbox control %x/%x %x/%x cmd used=%d/%d\n",
        readl(mb),readl(mb+4),readl(mb+16),readl(mb+20),!!readl(REQ),!!readl(REP));
    if(!idle_box()||readl(REQ)||readl(REP)||readl(SAMPLE_REQ)||readl(SAMPLE_REP)||
       readl(KEYBOX+8)||readl(KEYBOX+24)||readl(ALERT))return -EBUSY;
    return 0;
}
static void disconnect_hw(void)
{
    int i,bad=0;
    mutex_lock(&access_lock);
    active=false;
    mutex_unlock(&access_lock);
    hold_m0();
    if(clocked)clk_disable_unprepare(tickclk);
    if(mb_on){
        if(mapped){writel(0,REQ);writel(0,REP);writel(0,SAMPLE_REQ);writel(0,SAMPLE_REP);writel(0,ALERT);writel(0,KEYBOX+8);writel(0,KEYBOX+24);readl(REP);}
        clk_disable_unprepare(pclk);
    }
    if(mb)iounmap(mb);
    if(mb_acquired)release_mem_region(MBOX0,BOX_SIZE);
    if(!IS_ERR_OR_NULL(pclk))clk_put(pclk);
    if(touched&&!mapped){
        for(i=0;i<LEN/4;i++)writel(saved[i],sram+4*i);
        for(i=0;i<LEN/4;i++)bad+=saved[i]!=readl(sram+4*i);
        pr_info("g2-m0: SRAM restore mismatches=%d mask=%u\n",bad,readl(mask)&6);
    }
    memzero_explicit(saved,sizeof(saved));
    if(notifier)unregister_pm_notifier(&pm);
    if(mask)iounmap(mask);
    if(sram)iounmap(sram);
    if(claimed)release_mem_region(MASK_CON,4);
    if(acquired)release_mem_region(RAM,LEN);
    if(!IS_ERR_OR_NULL(bus))clk_put(bus);
    if(!IS_ERR_OR_NULL(tickclk))clk_put(tickclk);
}
static int __init begin(void)
{
    int ret=connect_hw(),i,used=0;
    if(ret)pr_info("g2-m0: connect error=%d ram=%u mask=%u mb=%u clk=%u\n",ret,acquired,claimed,mb_acquired,mb_on);
    if(ret)goto error;
    initmask=readl(mask)&6;
    for(i=0;i<LEN;i+=4)if(readl(sram+i))used++;
    pr_info("g2-m0: clocks off, hclk=%lu stclk=%lu mask=%u nonzero=%d/1024 fw=%zu\n",
        clk_get_rate(bus),clk_get_rate(tickclk),initmask,used,sizeof(fw));
    ret=inspect_ram();
    if(ret)goto error;
    if(!run)return 0;
    if(!used){ret=-EBUSY;goto error;}
    writel(0x00112233,REQ);
    writel(0x00112244,REP);
    writel(0x00112233,SAMPLE_REQ);
    writel(0x00112244,SAMPLE_REP);
    ret=readl(REQ)==0x112233 && readl(REP)==0x112244 &&
        readl(SAMPLE_REQ)==0x112233 && readl(SAMPLE_REP)==0x112244 && idle_box()?0:-EIO;
    writel(0,REQ);writel(0,REP);
    writel(0,SAMPLE_REQ);writel(0,SAMPLE_REP);
    if(ret)goto error;
    if(initmask&4){ret=-EBUSY;goto error;}
    ret=register_pm_notifier(&pm);
    if(ret)goto error;
    notifier=true;
    if(__clk_is_enabled(bus)||__clk_is_enabled(tickclk)){ret=-EBUSY;goto error;}
    for(i=0;i<LEN/4;i++)if(saved[i]!=readl(sram+i*4)){ret=-EBUSY;goto error;}
    touched=true;
    memcpy_toio(sram,fw,sizeof(fw));

    for(i=0;i<sizeof(fw);i++)if(readb(sram+i)!=fw[i]){ret=-EIO;goto error;}
    ret=sip_smc_mcu_config(RK_SIP_CFG_BUSMCU_0_ID,CONFIG_MCU_CODE_START_ADDR,RAM);
    pr_info("g2-m0: BUSMCU mapping result=%d\n",ret);
    if(ret){ret=-EIO;goto error;}
    /* After successful TCM remap this A7 window reads zero until reboot.
     * Never try to restore bytes through the inactive alias. */
    mapped=true;
    ret=clk_prepare_enable(tickclk);
    if(ret)goto error;
    clocked=true;
    ret=clk_prepare_enable(bus);
    if(ret)goto error;
    started=true;
    /* RK3506 fit_standalone_release: change only the MCU reset/mask pair.
     * Use external 24 MHz SysTick directly, no GRF calibration or UART. */
    writel(0x00060004,mask);
    readl(mask);
    msleep(270);
    pr_info("g2-m0: released mask=%u reply=%08x\n",readl(mask)&6,readl(REP));
    if(!(readl(REP)&BIT(31))||(readl(REP)&0xffffff)<4||!idle_box()||!(readl(ALERT)&BIT(30))){ret=-ETIMEDOUT;goto error;}
    mutex_lock(&access_lock);
    active=true;
    mutex_unlock(&access_lock);
    return 0;
error:
    disconnect_hw();
    return ret;
}
module_init(begin);
module_exit(disconnect_hw);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("RK3506G2 M0 timer and resource check");
