// SPDX-License-Identifier: GPL-2.0-only
/*
 * K81A 双电量计。按小米 dual_fuel_gauge_class.c 的并联电芯规则
 * 汇总只读遥测，电芯开关、保护、充电协商均由原有驱动管理。
 * MiCode/Xiaomi_Kernel_OpenSource 52a2f180865f8368828985d6384130acd093fa93
 * drivers/power/supply/qcom/dual_fuel_gauge_class.c
 */
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/power_supply.h>

static struct power_supply *master, *slave, *battery;

/* Health HAL 跳过 Device 范围的分电芯，只读取系统级 battery。 */
static int cell_scope(struct power_supply *psy, const struct power_supply_ext *ext,
		      void *data, enum power_supply_property prop,
		      union power_supply_propval *val)
{
	val->intval = POWER_SUPPLY_SCOPE_DEVICE;
	return 0;
}

static const enum power_supply_property cell_props[] = { POWER_SUPPLY_PROP_SCOPE };
static const struct power_supply_ext cell_ext = {
	.name = "elish_dual_fg",
	.properties = cell_props,
	.num_properties = ARRAY_SIZE(cell_props),
	.get_property = cell_scope,
};

static const enum power_supply_property battery_props[] = {
	POWER_SUPPLY_PROP_STATUS, POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_PRESENT, POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_VOLTAGE_NOW, POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_TEMP, POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_CAPACITY_LEVEL, POWER_SUPPLY_PROP_CYCLE_COUNT,
	POWER_SUPPLY_PROP_CHARGE_COUNTER, POWER_SUPPLY_PROP_CHARGE_NOW,
	POWER_SUPPLY_PROP_CHARGE_FULL, POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
	POWER_SUPPLY_PROP_ENERGY_FULL_DESIGN,
};

static int read_cells(enum power_supply_property prop, int *a, int *b)
{
	union power_supply_propval v;
	int ret;

	ret = power_supply_get_property(master, prop, &v);
	if (ret)
		return ret;
	*a = v.intval;
	ret = power_supply_get_property(slave, prop, &v);
	if (ret)
		return ret;
	*b = v.intval;
	return 0;
}

static int battery_get(struct power_supply *psy, enum power_supply_property prop,
		       union power_supply_propval *val)
{
	int a, b, full_a, full_b, weight, ret;

	/* bq27xxx 的剩余电量为 charge_now，与 Android charge_counter 同为 µAh。 */
	if (prop == POWER_SUPPLY_PROP_CHARGE_COUNTER)
		prop = POWER_SUPPLY_PROP_CHARGE_NOW;
	ret = read_cells(prop, &a, &b);
	if (ret)
		return ret;
	switch (prop) {
	case POWER_SUPPLY_PROP_CHARGE_NOW:
	case POWER_SUPPLY_PROP_CHARGE_FULL:
	case POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN:
	case POWER_SUPPLY_PROP_ENERGY_FULL_DESIGN:
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = a + b;
		break;
	case POWER_SUPPLY_PROP_CAPACITY:
		/* 原厂先算主电芯满充容量的整数百分比，再对加权电量四舍五入。 */
		ret = read_cells(POWER_SUPPLY_PROP_CHARGE_FULL, &full_a, &full_b);
		if (ret)
			return ret;
		if (full_a <= 0 || full_b <= 0)
			return -ENODATA;
		weight = full_a * 100 / (full_a + full_b);
		val->intval = DIV_ROUND_CLOSEST(weight * a + (100 - weight) * b, 100);
		break;
	case POWER_SUPPLY_PROP_TEMP:
		/* 原厂冷区分界为 15°C。温度单位为 0.1°C。 */
		val->intval = min(a, b) <= 150 ? min(a, b) : max(a, b);
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = max(a, b);
		break;
	case POWER_SUPPLY_PROP_CYCLE_COUNT:
	case POWER_SUPPLY_PROP_CAPACITY_LEVEL:
		val->intval = min(a, b);
		break;
	case POWER_SUPPLY_PROP_STATUS:
		/* 一颗充满时仍按另一颗的充放电状态上报。 */
		val->intval = a == POWER_SUPPLY_STATUS_FULL ? b : a;
		break;
	case POWER_SUPPLY_PROP_HEALTH:
		val->intval = a == POWER_SUPPLY_HEALTH_GOOD ? b : a;
		break;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = a && b;
		break;
	case POWER_SUPPLY_PROP_TECHNOLOGY:
		val->intval = a;
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static const struct power_supply_desc battery_desc = {
	.name = "battery",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = battery_props,
	.num_properties = ARRAY_SIZE(battery_props),
	.get_property = battery_get,
};

static int __init elish_fg_init(void)
{
	int ret;

	if (!of_machine_is_compatible("xiaomi,elish"))
		return -ENODEV;
	master = power_supply_get_by_name("bq27z561-1");
	slave = power_supply_get_by_name("bq27z561-0");
	if (!master || !slave) {
		ret = -ENODEV;
		goto put_cells;
	}
	/* 电量计编号取决于探测顺序。原厂主电芯接在 QUP SE13。 */
	if (to_i2c_client(slave->dev.parent)->adapter->nr == 13)
		swap(master, slave);
	battery = power_supply_register(master->dev.parent, &battery_desc, NULL);
	if (IS_ERR(battery)) {
		ret = PTR_ERR(battery);
		goto put_cells;
	}
	ret = power_supply_register_extension(master, &cell_ext, &battery->dev, NULL);
	if (ret)
		goto unregister;
	ret = power_supply_register_extension(slave, &cell_ext, &battery->dev, NULL);
	if (!ret)
		return 0;
	power_supply_unregister_extension(master, &cell_ext);
unregister:
	power_supply_unregister(battery);
put_cells:
	if (slave)
		power_supply_put(slave);
	if (master)
		power_supply_put(master);
	return ret;
}

static void __exit elish_fg_exit(void)
{
	power_supply_unregister_extension(slave, &cell_ext);
	power_supply_unregister_extension(master, &cell_ext);
	power_supply_unregister(battery);
	power_supply_put(slave);
	power_supply_put(master);
}

module_init(elish_fg_init);
module_exit(elish_fg_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Xiaomi elish dual GL56K251 battery reporting");
