// SPDX-License-Identifier: GPL-2.0-only
/* Explicit, reversible driver_override for this board's only SARADC. */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/clk.h>
#include <linux/interrupt.h>
#include <linux/irqdomain.h>
#include <linux/iopoll.h>
#include <linux/input.h>
#include <linux/regulator/consumer.h>
#include <linux/reset.h>
#include <linux/delay.h>

extern void __iomem *g2_m0_keybox(void);
static const char *const names[]={"loder-volume-down","recover-volume-up","g2-power-key"};
static const int codes[]={KEY_VOLUMEDOWN,KEY_VOLUMEUP,KEY_POWER};
struct keys {
    void __iomem *box;
    struct input_dev *in[3];
    struct reset_control *reset;
    unsigned int irq,seq,buttons,edges,missed;
    bool ready;
};
#define ARM_CMD 0x47324144u
#define REQUEST 0x08
#define RXINT 0x10
#define RXSTS 0x14
#define RAW 0x18
#define EVENT 0x1c
static irqreturn_t key_irq(int irq,void *arg)
{
    struct keys *k=arg;
    unsigned int msg,seq,n,i;
    if(!(readl(k->box+RXSTS)&1))return IRQ_NONE;
    msg=readl(k->box+EVENT);
    writel(1,k->box+RXSTS);
    seq=msg>>8;
    n=msg&7;
    if(seq!=((k->seq+1)&0xffffff))k->missed++;
    k->seq=seq;
    if(!READ_ONCE(k->ready))return IRQ_HANDLED;
    for(i=0;i<3;i++)if((n^k->buttons)&BIT(i)){
        input_report_key(k->in[i],codes[i],!!(n&BIT(i)));
        input_sync(k->in[i]);
        k->edges++;
    }
    k->buttons=n;
    return IRQ_HANDLED;
}
static ssize_t scan_show(struct device *dev,struct device_attribute *attr,char *buf)
{
    struct keys *k=dev_get_drvdata(dev);
    u32 raw=readl(k->box+RAW);
    return sysfs_emit(buf,"valid=%u adc0=%u adc1=%u adc2=%u keys=%u seq=%u edges=%u missed=%u\n",
        raw>>31,raw&1023,(raw>>10)&1023,(raw>>20)&1023,
        READ_ONCE(k->buttons),READ_ONCE(k->seq),READ_ONCE(k->edges),READ_ONCE(k->missed));
}
static DEVICE_ATTR_RO(scan);
static void stop_reporting(void *data)
{
    struct keys *k=data;
    WRITE_ONCE(k->ready,false);
    synchronize_irq(k->irq);
}
static void stop_scan(void *data)
{
    struct keys *k=data;
    u32 raw;
    WRITE_ONCE(k->ready,false);
    writel(0,k->box+REQUEST);
    /* Let any in-flight scan finish before Linux resumes ownership. */
    msleep(55);
    if(readl_poll_timeout(k->box+RAW,raw,!raw,1000,90000))
        dev_err(k->in[0]->dev.parent,"M0 failed to acknowledge SARADC stop\n");
    writel(BIT(16),k->box+RXINT);
    synchronize_irq(k->irq);
    writel(1,k->box+RXSTS);
    reset_control_assert(k->reset);
    usleep_range(10,20);
    reset_control_deassert(k->reset);
}
static void unmap(void *data)
{
    struct keys *k=data;
    irq_dispose_mapping(k->irq);
}
static int bind_keys(struct platform_device *pdev)
{
    struct device *dev=&pdev->dev;
    struct resource *r=platform_get_resource(pdev,IORESOURCE_MEM,0);
    struct device_node *gic;
    struct irq_fwspec spec={.param_count=3,.param={0,140,IRQ_TYPE_LEVEL_HIGH}};
    struct clk *clk;
    struct keys *k;
    void __iomem *regs;
    u32 raw=0;
    int ret,i;
    if(!r||r->start!=0xff4e8000||!of_device_is_compatible(dev->of_node,"rockchip,rk3506-saradc"))return -ENODEV;
    k=devm_kzalloc(dev,sizeof(*k),GFP_KERNEL);
    if(!k)return -ENOMEM;
    k->box=g2_m0_keybox();
    if(!k->box||readl(k->box+REQUEST)||readl(k->box+RXINT)!=0x100||readl(k->box+RXSTS))return -EBUSY;
    regs=devm_platform_ioremap_resource(pdev,0);
    if(IS_ERR(regs))return PTR_ERR(regs);
    ret=devm_regulator_get_enable(dev,"vref");
    if(ret)return ret;
    clk=devm_clk_get_enabled(dev,"apb_pclk");
    if(IS_ERR(clk))return PTR_ERR(clk);
    clk=devm_clk_get_enabled(dev,"saradc");
    if(IS_ERR(clk))return PTR_ERR(clk);
    if(clk_get_rate(clk)!=1500000)return -ERANGE;
    k->reset=devm_reset_control_get_exclusive(dev,"saradc-apb");
    if(IS_ERR(k->reset))return PTR_ERR(k->reset);
    for(i=0;i<3;i++){
        struct input_dev *in=devm_input_allocate_device(dev);
        if(!in)return -ENOMEM;
        k->in[i]=in;
        in->name=names[i];
        in->id.bustype=BUS_HOST;
        input_set_capability(in,EV_KEY,codes[i]);
        if(i!=2)__set_bit(EV_REP,in->evbit);
    }
    gic=of_find_compatible_node(NULL,NULL,"arm,gic-400");
    if(!gic)return -ENODEV;
    spec.fwnode=of_fwnode_handle(gic);
    if(irq_find_mapping(irq_find_host(gic),172)){of_node_put(gic);return -EBUSY;}
    k->irq=irq_create_fwspec_mapping(&spec);
    of_node_put(gic);
    if(!k->irq)return -ENXIO;
    ret=devm_add_action_or_reset(dev,unmap,k);
    if(ret)return ret;
    ret=devm_request_irq(dev,k->irq,key_irq,0,"g2-m0-buttons",k);
    if(ret)return ret;
    platform_set_drvdata(pdev,k);
    /* Install cleanup before any M0 access to the converter. */
    ret=devm_add_action_or_reset(dev,stop_scan,k);
    if(ret)return ret;
    writel(BIT(16)|1,k->box+RXINT);
    writel(ARM_CMD,k->box+REQUEST);
    msleep(170);
    raw=readl(k->box+RAW);
    dev_info(dev,"M0 raw=%08x evt=%08x irq=%u seq=%u mask=%x status=%x\n",raw,
        readl(k->box+EVENT),k->irq,k->seq,readl(k->box+RXINT),readl(k->box+RXSTS));
    if(!(raw&BIT(31))||!k->seq)return -EIO;
    for(i=0;i<3;i++)if(((raw>>(i*10))&1023)<700)return -EBUSY;
    for(i=0;i<3;i++){
        ret=input_register_device(k->in[i]);
        if(ret)return ret;
    }
    ret=devm_add_action_or_reset(dev,stop_reporting,k);
    if(ret)return ret;
    WRITE_ONCE(k->ready,true);
    return device_create_file(dev,&dev_attr_scan);
}
static int unbind_keys(struct platform_device *pdev)
{
    device_remove_file(&pdev->dev,&dev_attr_scan);
    return 0;
}
static struct platform_driver keys_driver={
    .probe=bind_keys,.remove=unbind_keys,.driver={.name="g2-m0-keys"},
};
module_platform_driver(keys_driver);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("RK3506G2 optional M0 ADC keys via mailbox 2");
