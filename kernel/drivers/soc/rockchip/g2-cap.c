// SPDX-License-Identifier: GPL-2.0-only
/* CW2217BAAD with a 10 milliohm shunt. Never program a lithium profile. */
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/power_supply.h>

/* Power up in the production battery mode. Lab override resets at boot. */
static bool supercap;
module_param(supercap, bool, 0644);
MODULE_PARM_DESC(supercap, "Use H1 2500 mF test capacitor instead of 1S battery");

struct g2_cap {
	struct i2c_client *client;
	u32 mf, full, cutoff;
	u32 cell_full, cell_empty, cell_mah;
};

static enum power_supply_property g2_props[] = {
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN,
	POWER_SUPPLY_PROP_VOLTAGE_MIN_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_NOW,
	POWER_SUPPLY_PROP_ENERGY_FULL_DESIGN,
	POWER_SUPPLY_PROP_ENERGY_NOW,
	POWER_SUPPLY_PROP_CAPACITY,
};

/* Loaded-voltage estimate. Full after taper ~4135 mV; 4120 mV display point. */
static int cell_percent(int mv)
{
	static const int curve[][2] = {
		{3400, 0}, {3500, 5}, {3600, 10}, {3700, 25}, {3750, 40},
		{3800, 55}, {3900, 75}, {4000, 85}, {4100, 95}, {4120, 100}
	};
	int i;

	if (mv <= curve[0][0])
		return 0;
	for (i = 1; i < ARRAY_SIZE(curve); i++) {
		int x = curve[i-1][0], y = curve[i-1][1];

		if (mv <= curve[i][0])
			return y + DIV_ROUND_CLOSEST((mv - x) * (curve[i][1] - y),
						      curve[i][0] - x);
	}
	return 100;
}

/* C[mF] * (V[mV]^2 - Vcut[mV]^2) / 7200000 gives usable uWh. */
static int g2_cap_get(struct power_supply *psy, enum power_supply_property prop,
		      union power_supply_propval *val)
{
	struct g2_cap *c = power_supply_get_drvdata(psy);
	u32 mv, span, available;
	bool lab = READ_ONCE(supercap);
	int raw, percent;

	span = c->full * c->full - c->cutoff * c->cutoff;
	switch (prop) {
	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = lab ? "CW2217-supercap-estimate" : "CW2217-1S-voltage-estimate";
		return 0;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN:
		val->intval = (lab ? c->full : c->cell_full) * 1000;
		return 0;
	case POWER_SUPPLY_PROP_VOLTAGE_MIN_DESIGN:
		val->intval = (lab ? c->cutoff : c->cell_empty) * 1000;
		return 0;
	case POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN:
		val->intval = lab ? DIV_ROUND_CLOSEST(c->mf * (c->full - c->cutoff), 3600)
				  : c->cell_mah * 1000;
		return 0;
	case POWER_SUPPLY_PROP_ENERGY_FULL_DESIGN:
		if (!lab)
			return -ENODATA;
		val->intval = DIV_ROUND_CLOSEST_ULL((u64)c->mf * span, 7200000);
		return 0;
	case POWER_SUPPLY_PROP_STATUS:
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		raw = i2c_smbus_read_word_swapped(c->client, 0x0e);
		if (raw < 0)
			return raw;
		/* U5 CSP is system GND, CSN is H1 negative. Verified on USB
		 * removal: positive ADC counts indicate battery discharge.
		 * Expose Linux current in uA, positive into the cell.
		 */
		val->intval = -(s16)raw * 160;
		if (prop == POWER_SUPPLY_PROP_STATUS) {
			if (val->intval <= -20000)
				val->intval = POWER_SUPPLY_STATUS_DISCHARGING;
			else if (val->intval >= 20000)
				val->intval = POWER_SUPPLY_STATUS_CHARGING;
			else
				val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
		}
		return 0;
	default:
		break;
	}

	raw = i2c_smbus_read_word_swapped(c->client, 0x02);
	if (raw < 0)
		return raw;
	if (!raw || raw > 17600)
		return -ENODATA;
	val->intval = raw * 625 / 2;
	if (prop == POWER_SUPPLY_PROP_VOLTAGE_NOW)
		return 0;
	if (!lab) {
		percent = cell_percent(DIV_ROUND_CLOSEST(val->intval, 1000));
		if (prop == POWER_SUPPLY_PROP_CHARGE_NOW)
			val->intval = c->cell_mah * percent * 10;
		else if (prop == POWER_SUPPLY_PROP_CAPACITY)
			val->intval = percent;
		else
			return -ENODATA;
		return 0;
	}
	mv = clamp_t(u32, DIV_ROUND_CLOSEST(val->intval, 1000), c->cutoff, c->full);
	available = mv * mv - c->cutoff * c->cutoff;
	if (prop == POWER_SUPPLY_PROP_CAPACITY)
		val->intval = DIV_ROUND_CLOSEST(available * 100, span);
	else if (prop == POWER_SUPPLY_PROP_CHARGE_NOW)
		val->intval = DIV_ROUND_CLOSEST(c->mf * (mv - c->cutoff), 3600);
	else if (prop == POWER_SUPPLY_PROP_ENERGY_NOW)
		val->intval = DIV_ROUND_CLOSEST_ULL((u64)c->mf * available, 7200000);
	else
		return -EINVAL;
	return 0;
}

static const struct power_supply_desc g2_cap_desc = {
	.name = "g2-storage",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = g2_props,
	.num_properties = ARRAY_SIZE(g2_props),
	.get_property = g2_cap_get,
};

static int g2_cap_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct power_supply_config cfg = { .of_node = dev->of_node };
	struct g2_cap *c;
	int mode, ret, i;

	c = devm_kzalloc(dev, sizeof(*c), GFP_KERNEL);
	if (!c)
		return -ENOMEM;
	c->client = client;
	cfg.drv_data = c;
	if (device_property_read_u32(dev, "capacitance-millifarads", &c->mf) ||
	    device_property_read_u32(dev, "full-millivolts", &c->full) ||
	    device_property_read_u32(dev, "cutoff-millivolts", &c->cutoff) ||
	    device_property_read_u32(dev, "cell-full-millivolts", &c->cell_full) ||
	    device_property_read_u32(dev, "cell-cutoff-millivolts", &c->cell_empty) ||
	    device_property_read_u32(dev, "cell-design-milliamp-hours", &c->cell_mah) ||
	    c->cell_full != 4170 || c->cell_empty != 3400 ||
	    !c->cell_mah || c->cell_mah > 100000 ||
	    !c->mf || c->mf > 100000 || c->cutoff < 2500 ||
	    c->full <= c->cutoff || c->full > 5500)
		return -EINVAL;
	if (i2c_smbus_read_byte_data(client, 0x00) != 0xa0)
		return -ENODEV;
	mode = i2c_smbus_read_byte_data(client, 0x08);
	if (mode == 0xf0) {
		ret = i2c_smbus_write_byte_data(client, 0x08, 0x30);
		if (ret < 0)
			return ret;
		msleep(40);
		ret = i2c_smbus_write_byte_data(client, 0x08, 0);
		if (ret < 0)
			return ret;
	} else if (mode) {
		return mode < 0 ? mode : -EINVAL;
	}
	for (i = 0; i < 25; i++) {
		ret = i2c_smbus_read_byte_data(client, 0xa7);
		if (ret >= 0 && (ret & 0x0c) == 0x0c)
			return PTR_ERR_OR_ZERO(devm_power_supply_register(dev,
						&g2_cap_desc, &cfg));
		msleep(100);
	}
	return -ETIMEDOUT;
}

static const struct of_device_id g2_cap_match[] = {
	{ .compatible = "rk3506g2,cw2217-storage" }, {}
};

static struct i2c_driver g2_cap_driver = {
	.driver = {
		.name = "g2-cw2217",
		.of_match_table = g2_cap_match,
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,
	},
	.probe_new = g2_cap_probe,
};
builtin_i2c_driver(g2_cap_driver);
