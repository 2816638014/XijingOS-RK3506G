// SPDX-License-Identifier: GPL-2.0-only
#include <linux/module.h>
#include <linux/of.h>
#include <linux/spi/spi.h>

/* One pixel, GRB wire order, 100/110 symbols at ~2.4 MHz.
 * 100 zero bytes on each side give >330 us reset low.
 */
struct g2_rgb {
	struct mutex lock;
	u32 rgb;
	u8 wire[209] __aligned(ARCH_DMA_MINALIGN);
};

static int g2_send(struct spi_device *spi, u32 rgb)
{
	struct g2_rgb *led = spi_get_drvdata(spi);
	u32 grb = ((rgb & 0xff00) << 8) | ((rgb >> 8) & 0xff00) | (rgb & 255);
	int i, ret;

	mutex_lock(&led->lock);
	for (i = 0; i < 3; i++) {
		u32 data = 0;
		int j;

		for (j = 0; j < 8; j++, grb <<= 1)
			data = (data << 3) | ((grb & BIT(23)) ? 6 : 4);
		led->wire[100 + i * 3] = data >> 16;
		led->wire[101 + i * 3] = data >> 8;
		led->wire[102 + i * 3] = data;
	}
	ret = spi_write(spi, led->wire, sizeof(led->wire));
	if (!ret)
		WRITE_ONCE(led->rgb, rgb);
	mutex_unlock(&led->lock);
	return ret;
}

static ssize_t rgb_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct g2_rgb *led = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%06x\n", READ_ONCE(led->rgb));
}

static ssize_t rgb_store(struct device *dev, struct device_attribute *attr,
			 const char *buf, size_t len)
{
	u32 rgb;
	int ret = kstrtou32(buf, 16, &rgb);

	if (ret || rgb > 0xffffff)
		return -EINVAL;
	ret = g2_send(to_spi_device(dev), rgb);
	return ret ? ret : len;
}
static DEVICE_ATTR_RW(rgb);

static int g2_rgb_probe(struct spi_device *spi)
{
	struct g2_rgb *led = devm_kzalloc(&spi->dev, sizeof(*led), GFP_KERNEL);
	int ret;

	if (!led)
		return -ENOMEM;
	mutex_init(&led->lock);
	spi_set_drvdata(spi, led);
	ret = g2_send(spi, 0);
	if (ret)
		return ret;
	return device_create_file(&spi->dev, &dev_attr_rgb);
}

static void g2_rgb_remove(struct spi_device *spi)
{
	device_remove_file(&spi->dev, &dev_attr_rgb);
	g2_send(spi, 0);
}

static void g2_rgb_shutdown(struct spi_device *spi)
{
	g2_send(spi, 0);
}

static const struct of_device_id g2_rgb_match[] = {
	{ .compatible = "rk3506g2,ws2812b" }, {}
};
static const struct spi_device_id g2_rgb_ids[] = {
	{ "ws2812b", 0 }, {}
};
static struct spi_driver g2_rgb_driver = {
	.driver = { .name = "g2-ws2812b", .of_match_table = g2_rgb_match },
	.id_table = g2_rgb_ids,
	.probe = g2_rgb_probe,
	.remove = g2_rgb_remove,
	.shutdown = g2_rgb_shutdown,
};
module_spi_driver(g2_rgb_driver);
