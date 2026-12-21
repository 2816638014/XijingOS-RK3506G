// SPDX-License-Identifier: GPL-2.0
/*
 * D300T9307V1 dx_touch, adapted from the panel vendor's ATK RK3506 driver.
 * Keep the vendor A1 version read, five contact records and type-B slots.
 */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/slab.h>

#define DX_POINTS	5
#define DX_RECORD_LEN	6
#define DX_FRAME_LEN	(1 + DX_RECORD_LEN * DX_POINTS)

struct dx_touch_dev {
	struct i2c_client *client;
	struct input_dev *input_dev;
	u32 abs_x_max;
	u32 abs_y_max;
	bool invert_x;
	bool parked;
	int irq;
	struct gpio_desc *reset;
};

static int dx_touch_i2c_read(struct i2c_client *client, u8 addr, u8 *buf, u16 len)
{
	struct i2c_msg msgs[] = {
		{ .addr = client->addr, .len = 1, .buf = &addr },
		{ .addr = client->addr, .flags = I2C_M_RD, .len = len, .buf = buf },
	};
	int ret = i2c_transfer(client->adapter, msgs, ARRAY_SIZE(msgs));

	if (ret == ARRAY_SIZE(msgs))
		return 0;
	return ret < 0 ? ret : -EIO;
}

/* A bus ACK alone cannot identify a working touch controller. */
static int ft5xx6_read_version(struct i2c_client *client)
{
	u8 buf[3], verify[3];
	int ret, i;

	for (i = 0; i < 3; i++) {
		if (i)
			msleep(40);
		ret = dx_touch_i2c_read(client, 0xa1, buf, sizeof(buf));
		if (ret)
			continue;
		if (!memchr_inv(buf, 0, sizeof(buf)) ||
		    !memchr_inv(buf, 0xff, sizeof(buf))) {
			ret = -ENODEV;
			continue;
		}
		msleep(10);
		ret = dx_touch_i2c_read(client, 0xa1, verify, sizeof(verify));
		if (ret)
			continue;
		if (!memcmp(buf, verify, sizeof(buf))) {
			dev_info(&client->dev, "DX touch version %3ph\n", buf);
			return 0;
		}
		ret = -ENODEV;
	}
	return ret;
}

static irqreturn_t dx_touch_irq_handler(int irq, void *dev_id)
{
	struct dx_touch_dev *ts = dev_id;
	struct input_dev *input = ts->input_dev;
	u8 point_data[DX_FRAME_LEN];
	unsigned int i, seen = 0, touch_num;
	int ret;

	ret = dx_touch_i2c_read(ts->client, 0x02, point_data, sizeof(point_data));
	if (ret) {
		dev_dbg_ratelimited(&ts->client->dev, "frame read: %d\n", ret);
		return IRQ_HANDLED;
	}

	touch_num = point_data[0] & 0x0f;
	if (touch_num > DX_POINTS)
		return IRQ_HANDLED;

	for (i = 0; i < DX_POINTS && touch_num; i++) {
		const u8 *touch_data = &point_data[1 + DX_RECORD_LEN * i];
		unsigned int event_flag = touch_data[0] >> 6;
		unsigned int touch_id = touch_data[2] >> 4;
		unsigned int input_x, input_y;

		/* Down or contact. DROP_UNUSED releases lifted fingers. */
		if (event_flag != 0 && event_flag != 2)
			continue;
		if (touch_id >= DX_POINTS || (seen & BIT(touch_id)))
			continue;
		input_x = ((touch_data[0] & 0x0f) << 8) | touch_data[1];
		input_y = ((touch_data[2] & 0x0f) << 8) | touch_data[3];
		input_x = min(input_x, ts->abs_x_max);
		input_y = min(input_y, ts->abs_y_max);
		if (ts->invert_x)
			input_x = ts->abs_x_max - input_x;

		input_mt_slot(input, touch_id);
		input_mt_report_slot_state(input, MT_TOOL_FINGER, true);
		input_report_abs(input, ABS_MT_POSITION_X, input_x);
		input_report_abs(input, ABS_MT_POSITION_Y, input_y);
		seen |= BIT(touch_id);
		touch_num--;
	}
	input_mt_sync_frame(input);
	input_sync(input);
	return IRQ_HANDLED;
}

/* input/inhibited closes the device while keeping evdev handles alive.
 * The touch supply is shared. Hold the dedicated RESET low and mask INT.
 * Only the first opener and the last close execute these callbacks.
 */
static void dx_touch_close(struct input_dev *input)
{
	struct dx_touch_dev *ts = input_get_drvdata(input);

	disable_irq(ts->irq);
	gpiod_set_value_cansleep(ts->reset, 1);
	ts->parked = true;
}

static int dx_touch_open(struct input_dev *input)
{
	struct dx_touch_dev *ts = input_get_drvdata(input);
	int ret;

	if (ts->parked) {
		msleep(20);
		gpiod_set_value_cansleep(ts->reset, 0);
		msleep(150);
		ret = ft5xx6_read_version(ts->client);
		if (ret) {
			gpiod_set_value_cansleep(ts->reset, 1);
			return ret;
		}
		ts->parked = false;
	}
	enable_irq(ts->irq);
	return 0;
}

static int dx_touch_ts_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct gpio_desc *reset, *intr;
	struct dx_touch_dev *ts;
	struct input_dev *input;
	u32 width, height;
	int ret, irq;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -EOPNOTSUPP;
	if (of_property_read_u32(dev->of_node, "max-x", &width) ||
	    of_property_read_u32(dev->of_node, "max-y", &height) ||
	    !width || !height || width > 4096 || height > 4096)
		return -EINVAL;

	ts = devm_kzalloc(dev, sizeof(*ts), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;
	ts->client = client;
	ts->abs_x_max = width - 1;
	ts->abs_y_max = height - 1;
	ts->invert_x = of_property_read_bool(dev->of_node, "touchscreen-inverted-x");

	intr = devm_gpiod_get(dev, "touch", GPIOD_IN);
	if (IS_ERR(intr))
		return dev_err_probe(dev, PTR_ERR(intr), "INT GPIO\n");
	irq = gpiod_to_irq(intr);
	if (irq < 0)
		return dev_err_probe(dev, irq, "INT IRQ\n");

	/* Logical high asserts the active-low TP reset. Never drive INT. */
	reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(reset))
		return dev_err_probe(dev, PTR_ERR(reset), "RESET GPIO\n");
	msleep(20);
	gpiod_set_value_cansleep(reset, 0);
	msleep(150);
	ret = ft5xx6_read_version(client);
	if (ret)
		return dev_err_probe(dev, ret, "no stable DX version at 0x%02x\n",
				     client->addr);

	ts->irq = irq;
	ts->reset = reset;
	ret = devm_request_threaded_irq(dev, irq, NULL, dx_touch_irq_handler,
					 IRQF_TRIGGER_FALLING | IRQF_ONESHOT |
					 IRQF_NO_AUTOEN, dev_name(dev), ts);
	if (ret)
		return ret;

	input = devm_input_allocate_device(dev);
	if (!input)
		return -ENOMEM;
	ts->input_dev = input;
	input->name = "dx touch screen";
	input->id.bustype = BUS_I2C;
	input_set_abs_params(input, ABS_MT_POSITION_X, 0, ts->abs_x_max, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, ts->abs_y_max, 0, 0);
	ret = input_mt_init_slots(input, DX_POINTS, INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
	if (ret)
		return ret;
	input_set_drvdata(input, ts);
	input->open = dx_touch_open;
	input->close = dx_touch_close;
	return input_register_device(input);
}

static const struct of_device_id dx_touch_of_match[] = {
	{ .compatible = "dx,touch" },
	{}
};
MODULE_DEVICE_TABLE(of, dx_touch_of_match);

static struct i2c_driver dx_touch_ts_driver = {
	.probe_new = dx_touch_ts_probe,
	.driver = {
		.name = "dx-touch",
		.of_match_table = dx_touch_of_match,
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,
	},
};
module_i2c_driver(dx_touch_ts_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Dx touch driver");
MODULE_AUTHOR("pzjiao2008@126.com");
