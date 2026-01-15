// SPDX-License-Identifier: GPL-2.0
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/device.h>
#include <linux/gpio/consumer.h>
#include <linux/platform_device.h>

#define CLASS_NAME "cable_detect"

enum {
	ANT0,
	ANT2,
	ANT8,
	ANT_MAX,
};

static const char * const ant_names[ANT_MAX] = { "ant0", "ant2", "ant8" };
static struct gpio_desc *ant_desc[ANT_MAX];

/* DT uses GPIO_ACTIVE_LOW, so logical 1 means the cable is present */
static const char * const cable_status[] = { "absent", "exist" };

static ssize_t ant_show(int idx, char *buf)
{
	int value;

	if (!ant_desc[idx])
		return -ENODEV;

	value = gpiod_get_value(ant_desc[idx]);
	if (value < 0)
		return value;

	return scnprintf(buf, PAGE_SIZE, "%s\n", cable_status[!!value]);
}

static ssize_t ant0_show(struct class *class, struct class_attribute *attr,
			 char *buf)
{
	return ant_show(ANT0, buf);
}
static CLASS_ATTR_RO(ant0);

static ssize_t ant2_show(struct class *class, struct class_attribute *attr,
			 char *buf)
{
	return ant_show(ANT2, buf);
}
static CLASS_ATTR_RO(ant2);

static ssize_t ant8_show(struct class *class, struct class_attribute *attr,
			 char *buf)
{
	return ant_show(ANT8, buf);
}
static CLASS_ATTR_RO(ant8);

static struct attribute *cable_class_attrs[] = {
	&class_attr_ant0.attr,
	&class_attr_ant2.attr,
	&class_attr_ant8.attr,
	NULL,
};
ATTRIBUTE_GROUPS(cable_class);

static struct class cable_class = {
	.name = CLASS_NAME,
	.owner = THIS_MODULE,
	.class_groups = cable_class_groups,
};

static int cable_parse_dt(struct device *dev)
{
	char prop[16];
	int i, found = 0;

	for (i = 0; i < ANT_MAX; i++) {
		snprintf(prop, sizeof(prop), "%s_present", ant_names[i]);

		/* an antenna that is not wired on this board is simply left out */
		ant_desc[i] = devm_gpiod_get_optional(dev, prop, GPIOD_IN);
		if (IS_ERR(ant_desc[i])) {
			int ret = PTR_ERR(ant_desc[i]);

			dev_err(dev, "get %s gpio failed, return %d\n", prop, ret);
			memset(ant_desc, 0, sizeof(ant_desc));
			return ret;
		}
		if (ant_desc[i])
			found++;
	}

	if (!found) {
		dev_err(dev, "no antenna present gpio in DT\n");
		return -ENODEV;
	}

	return 0;
}

static int cable_class_probe(struct platform_device *pdev)
{
	int ret;

	ret = cable_parse_dt(&pdev->dev);
	if (ret)
		return ret;

	ret = class_register(&cable_class);
	if (ret) {
		dev_err(&pdev->dev, "class_register fail\n");
		memset(ant_desc, 0, sizeof(ant_desc));
		return ret;
	}

	return 0;
}

static int cable_class_remove(struct platform_device *pdev)
{
	class_unregister(&cable_class);
	memset(ant_desc, 0, sizeof(ant_desc));
	return 0;
}

static const struct of_device_id cable_of_match[] = {
	{ .compatible = "noth,cable_detect", },
	{ },
};
MODULE_DEVICE_TABLE(of, cable_of_match);

static struct platform_driver cable_class_driver = {
	.probe	= cable_class_probe,
	.remove	= cable_class_remove,
	.driver	= {
		.name		= "cable_class",
		.of_match_table	= cable_of_match,
	},
};
module_platform_driver(cable_class_driver);

MODULE_DESCRIPTION("Nothing antenna cable detect driver");
MODULE_LICENSE("GPL v2");