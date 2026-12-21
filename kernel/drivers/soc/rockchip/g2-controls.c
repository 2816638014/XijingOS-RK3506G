// SPDX-License-Identifier: GPL-2.0-only
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/reboot.h>

/* The GEK100 latch must stay untouched through probe and normal reboot. */
static int g2_off(struct sys_off_data *data)
{
	struct gpio_desc *rst = data->cb_data;

	if (!gpiod_direction_output(rst, 1))
		mdelay(500);
	return NOTIFY_DONE;
}

static ssize_t wlan_disable_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	int val = gpiod_get_value_cansleep(dev_get_drvdata(dev));

	return val < 0 ? val : sysfs_emit(buf, "%d\n", val);
}

static ssize_t wlan_disable_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf, size_t len)
{
	bool val;
	int ret = kstrtobool(buf, &val);

	if (ret)
		return ret;
	gpiod_set_value_cansleep(dev_get_drvdata(dev), val);
	return len;
}
static DEVICE_ATTR_RW(wlan_disable);

static int g2_controls_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct gpio_desc *rst, *disable;
	int ret;

	rst = devm_gpiod_get(dev, "shutdown", GPIOD_IN);
	if (IS_ERR(rst))
		return dev_err_probe(dev, PTR_ERR(rst), "GEK100 RST\n");
	if (gpiod_cansleep(rst))
		return -EINVAL;
	disable = devm_gpiod_get(dev, "wlan-disable", GPIOD_OUT_LOW);
	if (IS_ERR(disable))
		return dev_err_probe(dev, PTR_ERR(disable), "WL_DIS\n");
	platform_set_drvdata(pdev, disable);
	ret = devm_register_sys_off_handler(dev, SYS_OFF_MODE_POWER_OFF,
					    SYS_OFF_PRIO_HIGH, g2_off, rst);
	if (ret)
		return dev_err_probe(dev, ret, "power-off handler\n");
	return device_create_file(dev, &dev_attr_wlan_disable);
}

static int g2_controls_remove(struct platform_device *pdev)
{
	device_remove_file(&pdev->dev, &dev_attr_wlan_disable);
	return 0;
}

static const struct of_device_id g2_controls_match[] = {
	{ .compatible = "rk3506g2,controls" }, {}
};
static struct platform_driver g2_controls = {
	.driver = { .name = "g2-controls", .of_match_table = g2_controls_match },
	.probe = g2_controls_probe,
	.remove = g2_controls_remove,
};
builtin_platform_driver(g2_controls);
