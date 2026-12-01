// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2020-2022 Nothing. All rights reserved.
 */

#define pr_fmt(fmt) "%s:%s " fmt, KBUILD_MODNAME, __func__

#include <linux/device.h>
#include <linux/err.h>
#include <linux/idr.h>
#include <linux/init.h>
#include <linux/kdev_t.h>
#include <linux/kernel.h>
#include <linux/limits.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/notifier.h>
#include <linux/nothing_thermal.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/thermal.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <linux/version.h>

enum {
	SHELL_FRONT = 0,
	SHELL_FRAME,
	SHELL_BACK,
	SHELL_MAX,
	MAX_SIZE
};

#define BUF_LEN		256
/* trips config */
#define TRIPS_NUM	2
#define TRIPS_HYST	1000
#define TRIPS_TEMP	125000

/* 5.4 thermal core has no struct thermal_trip, so keep our own. */
struct virtual_thermal_trip {
	int temperature;
	int hysteresis;
	enum thermal_trip_type type;
};

struct virtual_temp {
	struct thermal_zone_device *tzd;
	int id;

	/* trip data */
	int ntrips;
	struct virtual_thermal_trip *trips;
	int prev_low_trip;
	int prev_high_trip;
	int prev_temp;

	spinlock_t trips_lock;
};

static DEFINE_IDA(virtual_temp_ida);
static DEFINE_SPINLOCK(sync_temp_lock);
/* Protects virtual_ntc[] publication against sysfs access during remove */
static DEFINE_MUTEX(ntc_mutex);
static BLOCKING_NOTIFIER_HEAD(ntc_notifier);
static int virtual_temp[MAX_SIZE];
static struct virtual_temp *virtual_ntc[MAX_SIZE];

static const struct of_device_id virtual_of_match[] = {
	{ .compatible = "nothing,virtual-ntc" },
	{},
};
MODULE_DEVICE_TABLE(of, virtual_of_match);

static int get_temp(struct thermal_zone_device *tz, int *temp)
{
	struct virtual_temp *hst;

	if (!tz || !tz->devdata)
		return -EINVAL;

	hst = tz->devdata;
	*temp = READ_ONCE(virtual_temp[hst->id]);
	return 0;
}

static int get_trip_type(struct thermal_zone_device *tz, int trip,
			 enum thermal_trip_type *type)
{
	struct virtual_temp *hst = tz->devdata;

	if (trip >= hst->ntrips || trip < 0)
		return -EDOM;

	*type = hst->trips[trip].type;
	return 0;
}

static int get_trip_temp(struct thermal_zone_device *tz, int trip, int *temp)
{
	struct virtual_temp *hst = tz->devdata;
	unsigned long flags;

	if (trip >= hst->ntrips || trip < 0)
		return -EDOM;

	spin_lock_irqsave(&hst->trips_lock, flags);
	*temp = hst->trips[trip].temperature;
	spin_unlock_irqrestore(&hst->trips_lock, flags);
	return 0;
}

static int get_trip_hyst(struct thermal_zone_device *tz, int trip, int *hyst)
{
	struct virtual_temp *hst = tz->devdata;
	unsigned long flags;

	if (trip >= hst->ntrips || trip < 0)
		return -EDOM;

	spin_lock_irqsave(&hst->trips_lock, flags);
	*hyst = hst->trips[trip].hysteresis;
	spin_unlock_irqrestore(&hst->trips_lock, flags);
	return 0;
}

static int set_trip_temp(struct thermal_zone_device *tz, int trip, int temp)
{
	struct virtual_temp *hst = tz->devdata;
	unsigned long flags;

	if (trip >= hst->ntrips || trip < 0)
		return -EDOM;

	spin_lock_irqsave(&hst->trips_lock, flags);
	hst->trips[trip].temperature = temp;
	spin_unlock_irqrestore(&hst->trips_lock, flags);

	pr_info("trips[%d].temperature = %d\n", trip, temp);
	return 0;
}

static int set_trip_hyst(struct thermal_zone_device *tz, int trip, int hyst)
{
	struct virtual_temp *hst = tz->devdata;
	unsigned long flags;

	if (trip >= hst->ntrips || trip < 0)
		return -EDOM;

	spin_lock_irqsave(&hst->trips_lock, flags);
	hst->trips[trip].hysteresis = hyst;
	spin_unlock_irqrestore(&hst->trips_lock, flags);

	pr_info("trips[%d].hysteresis = %d\n", trip, hyst);
	return 0;
}

static struct thermal_zone_device_ops virtual_thermal_zone_ops = {
	.get_temp	= get_temp,
	.get_trip_type	= get_trip_type,
	.get_trip_temp	= get_trip_temp,
	.set_trip_temp	= set_trip_temp,
	.get_trip_hyst	= get_trip_hyst,
	.set_trip_hyst	= set_trip_hyst,
};

static int build_trips(struct virtual_temp *hst)
{
	int i;

	/* trips for qcom thermal-engine and thermal-hal */
	hst->ntrips = TRIPS_NUM;

	hst->trips = kcalloc(hst->ntrips, sizeof(*hst->trips), GFP_KERNEL);
	if (!hst->trips)
		return -ENOMEM;

	for (i = 0; i < hst->ntrips; i++) {
		hst->trips[i].hysteresis = TRIPS_HYST;
		hst->trips[i].temperature = TRIPS_TEMP;
		hst->trips[i].type = THERMAL_TRIP_PASSIVE;
	}

	return 0;
}

static int virtual_temp_probe(struct platform_device *pdev)
{
	struct device_node *dev_node = pdev->dev.of_node;
	struct thermal_zone_device *tz_dev;
	struct virtual_temp *hst;
	int ret = 0;
	int mask = 0;
	int id, i;

	if (!dev_node || !of_device_is_available(dev_node)) {
		pr_err("virtual-temp dev not found\n");
		return -ENODEV;
	}

	hst = kzalloc(sizeof(*hst), GFP_KERNEL);
	if (!hst)
		return -ENOMEM;

	/* virtual_temp[] and virtual_ntc[] only have MAX_SIZE slots */
	id = ida_simple_get(&virtual_temp_ida, 0, MAX_SIZE, GFP_KERNEL);
	if (id < 0) {
		pr_err("allocate virtual ntc id failed: %d\n", id);
		ret = id;
		goto err_free_mem;
	}
	hst->id = id;

	ret = build_trips(hst);
	if (ret < 0) {
		pr_err("build_trips failed\n");
		goto err_remove_id;
	}

	/* Must be ready before register: the core can call back right away */
	spin_lock_init(&hst->trips_lock);
	hst->prev_high_trip = INT_MAX;
	hst->prev_low_trip = -INT_MAX;
	hst->prev_temp = 0;

	for (i = 0; i < hst->ntrips; i++)
		mask |= 1 << i;

	tz_dev = thermal_zone_device_register(dev_node->name, hst->ntrips,
					      mask, hst,
					      &virtual_thermal_zone_ops,
					      NULL, 0, 0);
	if (IS_ERR_OR_NULL(tz_dev)) {
		pr_err("register thermal zone for virtual temp failed\n");
		ret = tz_dev ? PTR_ERR(tz_dev) : -ENODEV;
		goto err_free_trip;
	}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 7, 0)
	thermal_zone_device_enable(tz_dev);
#endif
	hst->tzd = tz_dev;

	platform_set_drvdata(pdev, hst);

	mutex_lock(&ntc_mutex);
	virtual_ntc[id] = hst;
	mutex_unlock(&ntc_mutex);

	return 0;

err_free_trip:
	kfree(hst->trips);
err_remove_id:
	ida_simple_remove(&virtual_temp_ida, id);
err_free_mem:
	kfree(hst);
	return ret;
}

static int virtual_temp_remove(struct platform_device *pdev)
{
	struct virtual_temp *hst = platform_get_drvdata(pdev);

	if (!hst)
		return 0;

	platform_set_drvdata(pdev, NULL);

	mutex_lock(&ntc_mutex);
	virtual_ntc[hst->id] = NULL;
	mutex_unlock(&ntc_mutex);

	thermal_zone_device_unregister(hst->tzd);
	ida_simple_remove(&virtual_temp_ida, hst->id);
	kfree(hst->trips);
	kfree(hst);

	return 0;
}

static struct platform_driver virtual_temp_platdrv = {
	.driver = {
		.name		= "virtual-temp",
		.owner		= THIS_MODULE,
		.of_match_table	= virtual_of_match,
	},
	.probe	= virtual_temp_probe,
	.remove	= virtual_temp_remove,
};

/* ---- in-kernel API (include/linux/nothing_thermal.h) ---- */

static int ntc_max_locked(void)
{
	int i, max = 0;

	for (i = 0; i < MAX_SIZE; i++)
		if (virtual_temp[i] > max)
			max = virtual_temp[i];
	return max;
}

int nothing_virtual_ntc_get_temp(unsigned int id, int *temp)
{
	unsigned long flags;

	if (id >= MAX_SIZE || !temp)
		return -EINVAL;

	spin_lock_irqsave(&sync_temp_lock, flags);
	*temp = virtual_temp[id];
	spin_unlock_irqrestore(&sync_temp_lock, flags);
	return 0;
}
EXPORT_SYMBOL(nothing_virtual_ntc_get_temp);

int nothing_virtual_ntc_get_max_temp(int *temp)
{
	unsigned long flags;

	if (!temp)
		return -EINVAL;

	spin_lock_irqsave(&sync_temp_lock, flags);
	*temp = ntc_max_locked();
	spin_unlock_irqrestore(&sync_temp_lock, flags);
	return 0;
}
EXPORT_SYMBOL(nothing_virtual_ntc_get_max_temp);

int nothing_virtual_ntc_register_notifier(struct notifier_block *nb)
{
	return blocking_notifier_chain_register(&ntc_notifier, nb);
}
EXPORT_SYMBOL(nothing_virtual_ntc_register_notifier);

int nothing_virtual_ntc_unregister_notifier(struct notifier_block *nb)
{
	return blocking_notifier_chain_unregister(&ntc_notifier, nb);
}
EXPORT_SYMBOL(nothing_virtual_ntc_unregister_notifier);

static ssize_t attr_store(struct device *dev, struct device_attribute *attr,
			  const char *buf, size_t count)
{
	struct virtual_temp *hst;
	struct nothing_ntc_event ev;
	int ret, temp, len, i;
	int low = -INT_MAX;
	int high = INT_MAX;
	unsigned int index = 0;
	char tmp[BUF_LEN + 1];
	unsigned long flags;
	bool is_trigger = false;

	if (count == 0)
		return 0;

	len = min_t(size_t, count, BUF_LEN);
	memcpy(tmp, buf, len);
	tmp[len] = '\0';

	ret = sscanf(tmp, "%u %d", &index, &temp);
	if (ret < 2) {
		pr_err("store failed, ret=%d\n", ret);
		return count;
	}

	if (index >= MAX_SIZE) {
		pr_err("store invalid params\n");
		return count;
	}

	mutex_lock(&ntc_mutex);
	hst = virtual_ntc[index];
	if (!hst) {
		mutex_unlock(&ntc_mutex);
		pr_err("virtual ntc %u not registered\n", index);
		return count;
	}

	spin_lock_irqsave(&hst->trips_lock, flags);
	for (i = 0; i < hst->ntrips; i++) {
		int trip_low, trip_high;

		trip_low = hst->trips[i].temperature - hst->trips[i].hysteresis;
		trip_high = hst->trips[i].temperature;

		if (trip_low < temp && trip_low > low)
			low = trip_low;

		if (trip_high > temp && trip_high < high)
			high = trip_high;
	}

	if (temp >= hst->prev_high_trip || temp <= hst->prev_low_trip) {
		pr_info("trigger! virtual_ntc[%u]: prev_low_trip = %d, prev_high_trip = %d\n",
			index, hst->prev_low_trip, hst->prev_high_trip);
		pr_info("virtual_ntc[%u]: trip_low = %d, trip_high = %d, temp = %d\n",
			index, low, high, temp);
		is_trigger = true;
	}

	hst->prev_low_trip = low;
	hst->prev_high_trip = high;
	spin_unlock_irqrestore(&hst->trips_lock, flags);

	if (abs(hst->prev_temp - temp) >= 1000)
		is_trigger = true;

	spin_lock_irqsave(&sync_temp_lock, flags);
	virtual_temp[index] = temp;
	ev.max_temp = ntc_max_locked();
	spin_unlock_irqrestore(&sync_temp_lock, flags);
	hst->prev_temp = temp;

	if (is_trigger && hst->tzd)
		thermal_zone_device_update(hst->tzd, THERMAL_TRIP_VIOLATED);

	mutex_unlock(&ntc_mutex);

	ev.id = index;
	ev.temp = temp;
	blocking_notifier_call_chain(&ntc_notifier, NOTHING_NTC_TEMP_UPDATE, &ev);

	return count;
}

static ssize_t attr_show(struct device *dev, struct device_attribute *attr,
			 char *buf)
{
	int temp;
	unsigned long flags;

	spin_lock_irqsave(&sync_temp_lock, flags);
	temp = ntc_max_locked();
	spin_unlock_irqrestore(&sync_temp_lock, flags);

	return scnprintf(buf, PAGE_SIZE, "%d\n", temp);
}

static struct class *virtual_temp_class;
static struct device *shell_dev;

static DEVICE_ATTR(data, 0644, attr_show, attr_store);

static int __init init_virtual_temp(void)
{
	int ret;

	pr_info("Init virtual_temp dev\n");

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
	virtual_temp_class = class_create("virtual_temp");
#else
	virtual_temp_class = class_create(THIS_MODULE, "virtual_temp");
#endif
	if (IS_ERR(virtual_temp_class)) {
		ret = PTR_ERR(virtual_temp_class);
		pr_err("Failed to create class\n");
		return ret;
	}

	shell_dev = device_create(virtual_temp_class, NULL, MKDEV(100, 0),
				  NULL, "shell");
	if (IS_ERR(shell_dev)) {
		ret = PTR_ERR(shell_dev);
		pr_err("Failed to create device\n");
		goto err_class;
	}

	ret = device_create_file(shell_dev, &dev_attr_data);
	if (ret < 0) {
		pr_err("Failed to create attribute file\n");
		goto err_device;
	}

	ret = platform_driver_register(&virtual_temp_platdrv);
	if (ret)
		goto err_file;

	return 0;

err_file:
	device_remove_file(shell_dev, &dev_attr_data);
err_device:
	device_destroy(virtual_temp_class, MKDEV(100, 0));
err_class:
	class_destroy(virtual_temp_class);
	return ret;
}

static void __exit cleanup_virtual_temp(void)
{
	pr_info("Cleanup virtual_temp\n");
	platform_driver_unregister(&virtual_temp_platdrv);
	device_remove_file(shell_dev, &dev_attr_data);
	device_destroy(virtual_temp_class, MKDEV(100, 0));
	class_destroy(virtual_temp_class);
}

module_init(init_virtual_temp);
module_exit(cleanup_virtual_temp);
MODULE_DESCRIPTION("Nothing virtual NTC thermal zones");
MODULE_LICENSE("GPL v2");
