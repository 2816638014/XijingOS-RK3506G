// SPDX-License-Identifier: GPL-2.0-only
/* RK3506G2: preserve the working boot voltage. No PWM, PLL or CRU register writes
 * here. ARMCLK uses either the PVTPLL or a divider of an existing system PLL. */
#include <linux/module.h>
#include <linux/cpu.h>
#include <linux/cpufreq.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/of.h>
#include <linux/mfd/syscon.h>
#include <linux/regmap.h>
#include <linux/delay.h>
#include <linux/mutex.h>

#define BOOT_HZ 1200000000UL
static struct clk *armclk;
static struct regmap *pvt;
static DEFINE_MUTEX(rate_lock);
/* One coherent snapshot. The oscillator keeps running even when ARMCLK is
 * using a divider, so never attribute its reading to a divided clock. */
static int snapshot(char *buf, const struct kernel_param *kp)
{
    struct clk *parent;
    unsigned int khz, a, b, osc = 0;
    int i;
    mutex_lock(&rate_lock);
    if (IS_ERR_OR_NULL(armclk)) {
        mutex_unlock(&rate_lock);
        return -ENODEV;
    }
    khz = clk_get_rate(armclk) / 1000;
    parent = clk_get_parent(armclk);
    if (!IS_ERR_OR_NULL(parent) && !strcmp(__clk_get_name(parent), "clk_core_pvtpll") &&
        !IS_ERR_OR_NULL(pvt) && !regmap_read(pvt, 0x18, &a)) {
        for (i = 0; i < 5; i++) {
            usleep_range(100, 180);
            if (regmap_read(pvt, 0x18, &b))
                break;
            if (b > 300 && b < 2400 && abs((int)a - (int)b) <= 3) {
                osc = b;
                break;
            }
            a = b;
        }
    }
    mutex_unlock(&rate_lock);
    return scnprintf(buf, PAGE_SIZE, "%u %u\n", khz, osc);
}
static const struct kernel_param_ops sample_ops = { .get = snapshot };
module_param_cb(clock_sample, &sample_ops, NULL, 0444);
MODULE_PARM_DESC(clock_sample, "CPU policy kHz, PVTPLL average count (zero if unavailable or divided)");
static const unsigned int candidates[] = {196608, 393216, 589824, 750000, 800000, 1008000, 1200000};
static struct cpufreq_frequency_table rates[ARRAY_SIZE(candidates)+1];
static unsigned int floor_khz = 589824;
module_param(floor_khz, uint, 0444);
MODULE_PARM_DESC(floor_khz,"Lower bound for exact BSP rates in kHz");
static int init_policy(struct cpufreq_policy *p)
{
    p->clk = armclk;
    cpufreq_generic_init(p, rates, 30000);
    return 0;
}
static int set_index(struct cpufreq_policy *p, unsigned int index)
{
    unsigned long rate = rates[index].frequency * 1000UL;
    int ret;
    mutex_lock(&rate_lock);
    ret = clk_set_rate(p->clk, rate);
    if (!ret && clk_get_rate(p->clk) != rate)
        ret = -EIO;
    mutex_unlock(&rate_lock);
    return ret;
}
static struct cpufreq_driver driver = {
    .name = "g2-shared",
    .init = init_policy,
    .verify = cpufreq_generic_frequency_table_verify,
    .target_index = set_index,
    .get = cpufreq_generic_get,
    .attr = cpufreq_generic_attr,
    .flags = CPUFREQ_NEED_INITIAL_FREQ_CHECK,
};
static int __init g2_init(void)
{
    struct device *cpu = get_cpu_device(0);
    struct clk *parent;
    int i, count = 0, ret = -ENODEV;
    if (!of_machine_is_compatible("rockchip,rk3506") || !cpu ||
        num_possible_cpus() != 3 || cpufreq_get_current_driver())
        return -ENODEV;
    armclk = clk_get(cpu, NULL);
    if (IS_ERR(armclk))
        return PTR_ERR(armclk);
    parent = clk_get_parent(armclk);
    if (strcmp(__clk_get_name(armclk), "armclk") || IS_ERR_OR_NULL(parent) ||
        strcmp(__clk_get_name(parent), "clk_core_pvtpll") ||
        clk_get_rate(armclk) != BOOT_HZ)
        goto out;
    if (floor_khz < 589824) {
        /* clk_round_rate alone cannot tell whether the CPUCLK notifier
         * will accept this rate. Older boot images lack the exact rows. */
        const unsigned int *support = __symbol_get("rk3506_g2_v0pll_low_khz");
        if (!support || *support != 196608) {
            pr_info("g2-shared: stock CPUCLK notifier, keep 589824 kHz floor\n");
            floor_khz = 589824;
        }
        if (support)
            __symbol_put("rk3506_g2_v0pll_low_khz");
    }
    if (floor_khz > 589824)
        goto out;
    for (i = 0; i < ARRAY_SIZE(candidates); i++) {
        unsigned long rate = candidates[i] * 1000UL;
        long actual = clk_round_rate(armclk, rate);
        pr_info("g2-shared: request %lu Hz, rounded %ld Hz\n", rate, actual);
        if (actual == rate && candidates[i] >= floor_khz)
            rates[count++].frequency = candidates[i];
        else if (candidates[i] >= 800000)
            goto out;
    }
    rates[count].frequency = CPUFREQ_TABLE_END;
    pvt = syscon_regmap_lookup_by_compatible("rockchip,rk3506-core-pvtpll");
    ret = cpufreq_register_driver(&driver);
    if (!ret)
        return 0;
out:
    clk_put(armclk);
    return ret;
}
static void __exit g2_exit(void)
{
    cpufreq_unregister_driver(&driver);
    clk_set_rate(armclk, BOOT_HZ);
    clk_put(armclk);
}
module_init(g2_init);
module_exit(g2_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("RK3506G2 shared clock CPUFreq with unchanged boot voltage");
