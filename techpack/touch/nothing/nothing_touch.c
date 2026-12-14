// SPDX-License-Identifier: GPL-2.0-only

#define pr_fmt(fmt) "nothing_touch: " fmt

#include <linux/bitops.h>
#include <linux/err.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/lockdep.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/uaccess.h>

#include "nothing_touch.h"

#define NOTHING_TOUCH_ARGS	4
#define NOTHING_TOUCH_IDS	2
#define NOTHING_TOUCH_CLASS	"nothing_touch"
#define NOTHING_TOUCH_DEVICE	"touch_dev"

static struct {
	struct mutex lock;
	const struct nothing_touch_ops *ops;
	void *priv;
	int values[NOTHING_TOUCH_VALUES];
	unsigned long user;
	unsigned long pending;
	bool suspended;
	int palm;
	struct class *class;
	struct device *dev;
} nt = {
	.lock = __MUTEX_INITIALIZER(nt.lock),
};

static void nothing_touch_notify(const char *name)
{
	struct device *dev = READ_ONCE(nt.dev);

	if (dev)
		sysfs_notify(&dev->kobj, NULL, name);
}

static bool nothing_touch_has(int mode)
{
	lockdep_assert_held(&nt.lock);

	return nt.ops && (nt.ops->modes & BIT(mode));
}

static int nothing_touch_apply(unsigned long changed)
{
	int ret;

	lockdep_assert_held(&nt.lock);

	if (!changed)
		return 0;

	if (nt.suspended) {
		nt.pending |= changed;
		return 0;
	}

	ret = nt.ops->apply(nt.priv, changed, nt.values);
	if (ret)
		nt.pending |= changed;

	return ret;
}

static int nothing_touch_set(int mode, int value)
{
	const struct nothing_touch_range *range;
	int ret = 0;

	if (mode < 0 || mode >= NOTHING_TOUCH_VALUES)
		return -EINVAL;

	mutex_lock(&nt.lock);
	if (!nt.ops) {
		ret = -ENODEV;
	} else if (nothing_touch_has(mode)) {
		range = &nt.ops->range[mode];
		nt.values[mode] = clamp(value, range->min, range->max);
		nt.user |= BIT(mode);
		ret = nothing_touch_apply(BIT(mode));
	}
	mutex_unlock(&nt.lock);

	return ret;
}

static int nothing_touch_current(int mode)
{
	int value;

	lockdep_assert_held(&nt.lock);

	if (nt.ops->get && !(nt.pending & BIT(mode))) {
		value = nt.ops->get(nt.priv, mode);
		if (value >= 0)
			return value;
	}

	return nt.values[mode];
}

static int nothing_touch_get(int mode, int type)
{
	int value = 0;

	mutex_lock(&nt.lock);
	if (nothing_touch_has(mode)) {
		switch (type) {
		case GET_CUR_VALUE:
			value = nothing_touch_current(mode);
			break;
		case GET_DEF_VALUE:
			value = nt.ops->range[mode].def;
			break;
		case GET_MIN_VALUE:
			value = nt.ops->range[mode].min;
			break;
		case GET_MAX_VALUE:
			value = nt.ops->range[mode].max;
			break;
		}
	}
	mutex_unlock(&nt.lock);

	return value;
}

static int nothing_touch_reset(int mode)
{
	unsigned long changed;
	int ret;
	int i;

	mutex_lock(&nt.lock);
	if (!nt.ops) {
		ret = -ENODEV;
		goto out;
	}

	if (mode == Touch_Game_Mode)
		changed = nt.ops->modes &
			  GENMASK(Touch_Edge_Filter, Touch_Game_Mode);
	else
		changed = nt.ops->modes & BIT(mode);

	for_each_set_bit(i, &changed, NOTHING_TOUCH_VALUES)
		nt.values[i] = nt.ops->range[i].def;

	nt.user &= ~changed;
	ret = nothing_touch_apply(changed);
out:
	mutex_unlock(&nt.lock);

	return ret;
}

int nothing_touch_register(const struct nothing_touch_ops *ops, void *priv)
{
	int value;
	int i;

	if (!ops || !ops->apply || !priv)
		return -EINVAL;

	mutex_lock(&nt.lock);
	if (nt.ops) {
		mutex_unlock(&nt.lock);
		pr_err("already bound to another touch driver\n");
		return -EBUSY;
	}

	nt.ops = ops;
	nt.priv = priv;
	nt.user = 0;
	nt.pending = 0;
	nt.suspended = false;

	for (i = 0; i < NOTHING_TOUCH_VALUES; i++) {
		nt.values[i] = ops->range[i].def;
		if (ops->get && (ops->modes & BIT(i))) {
			value = ops->get(priv, i);
			if (value >= 0)
				nt.values[i] = value;
		}
	}
	mutex_unlock(&nt.lock);

	if (!READ_ONCE(nt.dev))
		pr_warn("no nothing,touch node bound, userspace interface unavailable\n");

	pr_info("registered vendor '%c' modes 0x%lx\n", ops->vendor, ops->modes);

	return 0;
}
EXPORT_SYMBOL_GPL(nothing_touch_register);

void nothing_touch_unregister(void *priv)
{
	bool bound = false;

	mutex_lock(&nt.lock);
	if (nt.ops && nt.priv == priv) {
		nt.ops = NULL;
		nt.priv = NULL;
		nt.user = 0;
		nt.pending = 0;
		bound = true;
	}
	mutex_unlock(&nt.lock);

	if (bound) {
		pr_info("unregistered\n");
		nothing_touch_report_palm(false);
	}
}
EXPORT_SYMBOL_GPL(nothing_touch_unregister);

void nothing_touch_report_palm(bool on)
{
	if (xchg(&nt.palm, on) != on)
		nothing_touch_notify("palm_sensor");
}
EXPORT_SYMBOL_GPL(nothing_touch_report_palm);

void nothing_touch_suspend(void *priv)
{
	mutex_lock(&nt.lock);
	if (!nt.ops || nt.priv != priv) {
		mutex_unlock(&nt.lock);
		return;
	}
	nt.suspended = true;
	mutex_unlock(&nt.lock);

	nothing_touch_report_palm(false);
	nothing_touch_notify("suspend_state");
}
EXPORT_SYMBOL_GPL(nothing_touch_suspend);

void nothing_touch_resume(void *priv)
{
	unsigned long changed;

	mutex_lock(&nt.lock);
	if (!nt.ops || nt.priv != priv) {
		mutex_unlock(&nt.lock);
		return;
	}
	nt.suspended = false;
	changed = nt.pending | (nt.user & nt.ops->reset_lost);
	nt.pending = 0;
	if (nothing_touch_apply(changed))
		pr_err("failed to restore modes 0x%lx\n", changed);
	mutex_unlock(&nt.lock);

	nothing_touch_notify("suspend_state");
}
EXPORT_SYMBOL_GPL(nothing_touch_resume);

struct class *get_nothing_touch_class(void)
{
	return nt.class;
}
EXPORT_SYMBOL_GPL(get_nothing_touch_class);

static long nothing_touch_ioctl(struct file *file, unsigned int cmd,
				unsigned long arg)
{
	int __user *argp = (int __user *)arg;
	int args[NOTHING_TOUCH_ARGS];
	int type = _IOC_NR(cmd);
	int mode, i;

	if (copy_from_user(args, argp, sizeof(args)))
		return -EFAULT;

	mode = args[1];
	if (args[0] < 0 || args[0] >= NOTHING_TOUCH_IDS ||
	    mode < 0 || mode >= Touch_Mode_NUM)
		return -EINVAL;

	if (args[0]) {
		memset(args, 0, sizeof(args));
		goto out;
	}

	switch (type) {
	case SET_CUR_VALUE:
		args[0] = nothing_touch_set(mode, args[2]);
		break;
	case GET_CUR_VALUE:
	case GET_DEF_VALUE:
	case GET_MIN_VALUE:
	case GET_MAX_VALUE:
		args[0] = nothing_touch_get(mode, type);
		break;
	case GET_MODE_VALUE:
		for (i = 0; i < NOTHING_TOUCH_ARGS; i++)
			args[i] = nothing_touch_get(mode, GET_CUR_VALUE + i);
		break;
	case RESET_MODE:
		args[0] = nothing_touch_reset(mode);
		break;
	case SET_LONG_VALUE:
		args[0] = 0;
		break;
	default:
		return -EINVAL;
	}
out:
	return copy_to_user(argp, args, sizeof(args)) ? -EFAULT : 0;
}

static const struct file_operations nothing_touch_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = nothing_touch_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
	.llseek = no_llseek,
};

static struct miscdevice nothing_touch_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "nothing-touch",
	.fops = &nothing_touch_fops,
};

static ssize_t palm_sensor_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%d\n", READ_ONCE(nt.palm));
}

static ssize_t palm_sensor_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf, size_t count)
{
	int input;
	int ret;

	ret = kstrtoint(buf, 0, &input);
	if (ret)
		return ret;

	ret = nothing_touch_set(NOTHING_TOUCH_PALM, !!input);
	if (ret)
		return ret;

	if (!input)
		nothing_touch_report_palm(false);

	return count;
}

static ssize_t nothing_touch_panel_show(char *buf, int index)
{
	ssize_t len = 0;

	mutex_lock(&nt.lock);
	if (nt.ops && nt.ops->panel_info)
		len = sysfs_emit(buf, "%c", nt.ops->panel_info(nt.priv, index));
	mutex_unlock(&nt.lock);

	return len;
}

static ssize_t panel_vendor_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	return nothing_touch_panel_show(buf, NOTHING_TOUCH_PANEL_VENDOR);
}

static ssize_t panel_display_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	return nothing_touch_panel_show(buf, NOTHING_TOUCH_PANEL_DISPLAY);
}

static ssize_t panel_color_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	return nothing_touch_panel_show(buf, NOTHING_TOUCH_PANEL_COLOR);
}

static ssize_t touch_vendor_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	ssize_t len = 0;

	mutex_lock(&nt.lock);
	if (nt.ops)
		len = sysfs_emit(buf, "%c", nt.ops->vendor);
	mutex_unlock(&nt.lock);

	return len;
}

static ssize_t suspend_state_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%d\n", READ_ONCE(nt.suspended));
}

static DEVICE_ATTR(palm_sensor, 0664, palm_sensor_show, palm_sensor_store);
static DEVICE_ATTR_RO(panel_vendor);
static DEVICE_ATTR_RO(panel_display);
static DEVICE_ATTR_RO(panel_color);
static DEVICE_ATTR_RO(touch_vendor);
static DEVICE_ATTR_RO(suspend_state);

static struct attribute *nothing_touch_attrs[] = {
	&dev_attr_palm_sensor.attr,
	&dev_attr_panel_vendor.attr,
	&dev_attr_panel_display.attr,
	&dev_attr_panel_color.attr,
	&dev_attr_touch_vendor.attr,
	&dev_attr_suspend_state.attr,
	NULL,
};
ATTRIBUTE_GROUPS(nothing_touch);

static int nothing_touch_probe(struct platform_device *pdev)
{
	struct device *dev;
	int ret;

	if (nt.class)
		return -EBUSY;

	nt.class = class_create(THIS_MODULE, NOTHING_TOUCH_CLASS);
	if (IS_ERR(nt.class)) {
		ret = PTR_ERR(nt.class);
		nt.class = NULL;
		return ret;
	}

	dev = device_create_with_groups(nt.class, NULL, 0, NULL,
					nothing_touch_groups,
					NOTHING_TOUCH_DEVICE);
	if (IS_ERR(dev)) {
		ret = PTR_ERR(dev);
		goto err_class;
	}
	WRITE_ONCE(nt.dev, dev);

	ret = misc_register(&nothing_touch_misc);
	if (ret)
		goto err_device;

	pr_info("ready: /dev/%s /sys/class/%s/%s\n", nothing_touch_misc.name,
		NOTHING_TOUCH_CLASS, NOTHING_TOUCH_DEVICE);

	return 0;

err_device:
	WRITE_ONCE(nt.dev, NULL);
	device_unregister(dev);
err_class:
	class_destroy(nt.class);
	nt.class = NULL;
	return ret;
}

static int nothing_touch_remove(struct platform_device *pdev)
{
	struct device *dev = nt.dev;

	misc_deregister(&nothing_touch_misc);
	WRITE_ONCE(nt.dev, NULL);
	device_unregister(dev);
	class_destroy(nt.class);
	nt.class = NULL;

	return 0;
}

static const struct of_device_id nothing_touch_of_match[] = {
	{ .compatible = "nothing,touch", },
	{},
};

static struct platform_driver nothing_touch_driver = {
	.probe = nothing_touch_probe,
	.remove = nothing_touch_remove,
	.driver = {
		.name = "nothing-touch",
		.of_match_table = of_match_ptr(nothing_touch_of_match),
	},
};
module_platform_driver(nothing_touch_driver);

MODULE_DESCRIPTION("Nothing Touch Board");
MODULE_LICENSE("GPL");
