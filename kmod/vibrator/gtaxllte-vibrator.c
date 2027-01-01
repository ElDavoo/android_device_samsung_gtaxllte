// SPDX-License-Identifier: GPL-2.0-only
/*
 * Vibration motor of the Samsung Galaxy Tab A 10.1 (2016) LTE (SM-T585)
 *
 * The motor hangs on LDO2 of the SM5703 charger chip ("VDD_MOTOR_3.3" in the
 * vendor's device tree) and is only switched on and off, at 3.3 V. The Wi-Fi
 * model has no motor. The chip's own driver keeps the register map; no other
 * driver uses this register.
 */
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/mfd/sm5703.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/workqueue.h>

#define LDO_VOLT_MASK	GENMASK(2, 0)
#define LDO_VOLT_3V3	5
#define LDO_EN		BIT(3)

struct motor {
	struct device *chip;
	struct regmap *regmap;
	struct work_struct work;
	bool on;
};

static void motor_set(struct motor *m, bool on)
{
	int ret = regmap_update_bits(m->regmap, SM5703_REG_LDO2, LDO_VOLT_MASK | LDO_EN,
				     LDO_VOLT_3V3 | (on ? LDO_EN : 0));
	if (ret)
		dev_err_ratelimited(m->chip, "cannot switch the motor: %d\n", ret);
}

static void motor_work(struct work_struct *work)
{
	struct motor *m = container_of(work, struct motor, work);

	motor_set(m, READ_ONCE(m->on));
}

/* called with a spinlock held: the register is written later */
static int motor_play(struct input_dev *input, void *data, struct ff_effect *effect)
{
	struct motor *m = input_get_drvdata(input);

	WRITE_ONCE(m->on, effect->u.rumble.strong_magnitude || effect->u.rumble.weak_magnitude);
	schedule_work(&m->work);
	return 0;
}

static void motor_close(struct input_dev *input)
{
	struct motor *m = input_get_drvdata(input);

	cancel_work_sync(&m->work);
	WRITE_ONCE(m->on, false);
	motor_set(m, false);
}

static void motor_put_chip(void *chip)
{
	put_device(chip);
}

static int motor_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct i2c_client *client;
	struct device_node *np;
	struct input_dev *input;
	struct motor *m;
	int ret;

	m = devm_kzalloc(dev, sizeof(*m), GFP_KERNEL);
	if (!m)
		return -ENOMEM;

	np = of_find_compatible_node(NULL, NULL, "siliconmitus,sm5703");
	client = of_find_i2c_device_by_node(np);
	of_node_put(np);
	if (!client)
		return dev_err_probe(dev, -ENODEV, "no SM5703\n");
	m->chip = &client->dev;
	ret = devm_add_action_or_reset(dev, motor_put_chip, m->chip);
	if (ret)
		return ret;
	m->regmap = dev_get_regmap(m->chip, NULL);
	if (!m->regmap)
		return dev_err_probe(dev, -ENODEV, "the driver of the SM5703 is not running\n");

	INIT_WORK(&m->work, motor_work);
	motor_set(m, false);

	input = devm_input_allocate_device(dev);
	if (!input)
		return -ENOMEM;
	input->name = "gtaxllte vibrator";
	input->id.bustype = BUS_HOST;
	input->close = motor_close;
	input_set_drvdata(input, m);
	input_set_capability(input, EV_FF, FF_RUMBLE);
	ret = input_ff_create_memless(input, NULL, motor_play);
	if (ret)
		return ret;
	platform_set_drvdata(pdev, m);
	return input_register_device(input);
}

static int motor_suspend(struct device *dev)
{
	struct motor *m = dev_get_drvdata(dev);

	cancel_work_sync(&m->work);
	motor_set(m, false);
	return 0;
}

static void motor_shutdown(struct platform_device *pdev)
{
	motor_suspend(&pdev->dev);
}

static DEFINE_SIMPLE_DEV_PM_OPS(motor_pm_ops, motor_suspend, NULL);

/*
 * The module has no hardware of its own in the device tree: the alias of the
 * charger chip makes ueventd load it. init refuses every other board.
 */
static const struct of_device_id motor_of_match[] = {
	{ .compatible = "siliconmitus,sm5703" },
	{ }
};
MODULE_DEVICE_TABLE(of, motor_of_match);

static struct platform_driver motor_driver = {
	.probe = motor_probe,
	.shutdown = motor_shutdown,
	.driver = {
		.name = "gtaxllte-vibrator",
		.pm = pm_sleep_ptr(&motor_pm_ops),
	},
};

static struct platform_device *motor_device;

static int __init motor_init(void)
{
	int ret;

	if (!of_machine_is_compatible("samsung,gtaxllte"))
		return -ENODEV;
	ret = platform_driver_register(&motor_driver);
	if (ret)
		return ret;
	motor_device = platform_device_register_simple("gtaxllte-vibrator", PLATFORM_DEVID_NONE, NULL, 0);
	if (IS_ERR(motor_device)) {
		platform_driver_unregister(&motor_driver);
		return PTR_ERR(motor_device);
	}
	return 0;
}
module_init(motor_init);

static void __exit motor_exit(void)
{
	platform_device_unregister(motor_device);
	platform_driver_unregister(&motor_driver);
}
module_exit(motor_exit);

MODULE_DESCRIPTION("Vibration motor of the Galaxy Tab A 10.1 (2016) LTE");
MODULE_LICENSE("GPL");
