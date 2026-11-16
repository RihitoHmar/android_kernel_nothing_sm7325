// SPDX-License-Identifier: GPL-2.0-only

#include <linux/cpu_cooling.h>
#include <linux/cpufreq.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/idr.h>
#include <linux/kdev_t.h>
#include <linux/kernfs.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/power_supply.h>
#include <linux/pm_qos.h>
#include <linux/reboot.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/suspend.h>
#include <linux/thermal.h>
#if IS_ENABLED(CONFIG_DRM_PANEL) && IS_ENABLED(CONFIG_QCOM_PANEL_EVENT_NOTIFIER)
#define NOTHING_THERMAL_PANEL_NOTIFIER
#include <drm/drm_panel.h>
#include <linux/soc/qcom/panel_event_notifier.h>
#include <linux/workqueue.h>
#endif

#include <net/netlink.h>
#include <net/genetlink.h>

#include "thermal_core.h"
#include "../base/base.h"

#define CPUFREQ_LIMIT_LEVEL_MARGIN	3

#ifdef NOTHING_THERMAL_PANEL_NOTIFIER
#define PANEL_REG_RETRY_MS	1000
#define PANEL_REG_MAX_TRIES	60

static void *panel_cookie;
static bool panel_notifier_registered;
static int panel_reg_tries;
static struct delayed_work panel_reg_work;
#endif

static struct nothing_thermal_device {
	struct device *dev;
	struct class *class;
	struct attribute_group attrs;
} nothing_thermal_dev;

static struct usb_monitor {
	struct notifier_block psy_nb;
	struct work_struct usb_state_work;
	int usb_online;
} usb_state;

struct freq_table {
	u32 frequency;
};

struct cpufreq_device {
	int id;
	unsigned int cpufreq_state;
	unsigned int max_level;
	struct freq_table *freq_table;	/* In descending order */
	struct cpufreq_policy *policy;
	struct list_head node;
	struct freq_qos_request *qos_req;
};

static int screen_state = 0;
static int screen_last_status = 0;

static atomic_t balance_mode = ATOMIC_INIT(0);
static atomic_t charger_temp = ATOMIC_INIT(-1);
static atomic_t flash_state = ATOMIC_INIT(0);
static atomic_t market_download_limit = ATOMIC_INIT(0);
static atomic_t modem_limit = ATOMIC_INIT(0);
static atomic_t poor_modem_limit = ATOMIC_INIT(0);
static atomic_t temp_state = ATOMIC_INIT(0);
static atomic_t sconfig = ATOMIC_INIT(10);
static atomic_t wifi_limit = ATOMIC_INIT(0);

static const char *board_sensor;
static char boost[128];
static char board_sensor_temp[128];
static char board_sensor_second_temp[128];

static LIST_HEAD(cpufreq_dev_list);
static DEFINE_MUTEX(cpufreq_list_lock);
static DEFINE_PER_CPU(struct freq_qos_request, qos_req);

static int cpufreq_set_level(struct cpufreq_device *cdev, unsigned long state)
{
	/* Request state should be less than max_level */
	if (state > cdev->max_level)
		return -EINVAL;

	/* Check if the old cooling action is same as new cooling action */
	if (cdev->cpufreq_state == state)
		return 0;

	cdev->cpufreq_state = state;
	return freq_qos_update_request(cdev->qos_req,
				       cdev->freq_table[state].frequency);
}

static void cpu_limits_set_level(unsigned int cpu, unsigned int max_freq)
{
	struct cpufreq_device *cpufreq_dev;
	unsigned int level = 0;

	list_for_each_entry(cpufreq_dev, &cpufreq_dev_list, node) {
		if (cpufreq_dev->id == cpu) {
			for (level = 0; level <= cpufreq_dev->max_level; level++) {
				if (max_freq >= cpufreq_dev->freq_table[level].frequency) {
					if (level >= CPUFREQ_LIMIT_LEVEL_MARGIN)
						level -= CPUFREQ_LIMIT_LEVEL_MARGIN;
					else
						level = 0;
					cpufreq_set_level(cpufreq_dev, level);
					break;
				}
			}
			break;
		}
	}
}

static unsigned int find_next_max(struct cpufreq_frequency_table *table,
				  unsigned int prev_max)
{
	struct cpufreq_frequency_table *pos;
	unsigned int max = 0;

	cpufreq_for_each_valid_entry(pos, table) {
		if (pos->frequency > max && pos->frequency < prev_max)
			max = pos->frequency;
	}

	return max;
}

static int cpu_thermal_init(void)
{
	int cpu, ret = 0;
	struct cpufreq_policy *policy;
	struct freq_qos_request *req;

	for_each_possible_cpu(cpu) {
		unsigned int i, freq;
		struct cpufreq_device *cpufreq_dev;

		req = &per_cpu(qos_req, cpu);
		policy = cpufreq_cpu_get(cpu);
		if (!policy) {
			pr_err("%s: cpufreq policy not found for cpu%d\n",
			       __func__, cpu);
			return -ESRCH;
		}

		i = cpufreq_table_count_valid_entries(policy);
		if (!i) {
			pr_err("%s: CPUFreq table not found or has no valid entries\n",
			       __func__);
			cpufreq_cpu_put(policy);
			return -ENODEV;
		}

		cpufreq_dev = kzalloc(sizeof(*cpufreq_dev), GFP_KERNEL);
		if (!cpufreq_dev) {
			cpufreq_cpu_put(policy);
			return -ENOMEM;
		}

		cpufreq_dev->policy = policy;
		cpufreq_dev->qos_req = req;

		/* max_level is an index, not a counter */
		cpufreq_dev->max_level = i - 1;
		cpufreq_dev->id = policy->cpu;

		cpufreq_dev->freq_table = kmalloc_array(i, sizeof(*cpufreq_dev->freq_table), GFP_KERNEL);
		if (!cpufreq_dev->freq_table) {
			kfree(cpufreq_dev);
			cpufreq_cpu_put(policy);
			return -ENOMEM;
		}

		/* Fill freq-table in descending order of frequencies */
		for (i = 0, freq = -1; i <= cpufreq_dev->max_level; i++) {
			freq = find_next_max(policy->freq_table, freq);
			cpufreq_dev->freq_table[i].frequency = freq;

			/* Warn for duplicate entries */
			if (!freq)
				pr_warn("%s: table has duplicate entries\n",
					__func__);
		}

		ret = freq_qos_add_request(&policy->constraints, cpufreq_dev->qos_req,
					   FREQ_QOS_MAX, cpufreq_dev->freq_table[0].frequency);
		if (ret < 0) {
			pr_err("%s: Failed to add freq constraint (%d)\n",
			       __func__, ret);
			kfree(cpufreq_dev->freq_table);
			kfree(cpufreq_dev);
			cpufreq_cpu_put(policy);
			return ret;
		}
		mutex_lock(&cpufreq_list_lock);
		list_add(&cpufreq_dev->node, &cpufreq_dev_list);
		mutex_unlock(&cpufreq_list_lock);
	}
	return ret;
}

static void nothing_thermal_cpu_destroy(void)
{
	struct cpufreq_device *priv, *tmp;

	list_for_each_entry_safe(priv, tmp, &cpufreq_dev_list, node) {
		freq_qos_remove_request(priv->qos_req);
		list_del(&priv->node);
		kfree(priv->freq_table);
		kfree(priv);
	}
}

/*
 * Nothing thermal Interface Attributes
 */
static ssize_t thermal_balance_mode_show(struct device *dev,
					 struct device_attribute *attr,
					 char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&balance_mode));
}

static ssize_t thermal_balance_mode_store(struct device *dev,
					  struct device_attribute *attr,
					  const char *buf, size_t len)
{
	int val = -1;
	val = simple_strtol(buf, NULL, 10);
	atomic_set(&balance_mode, val);

	return len;
}

static DEVICE_ATTR(balance_mode, 0664, thermal_balance_mode_show,
		   thermal_balance_mode_store);

static ssize_t thermal_board_sensor_show(struct device *dev,
					 struct device_attribute *attr,
					 char *buf)
{
	if (!board_sensor)
		board_sensor = "invalid";

	return snprintf(buf, PAGE_SIZE, "%s", board_sensor);
}
static DEVICE_ATTR(board_sensor, 0664, thermal_board_sensor_show, NULL);

static ssize_t thermal_board_sensor_temp_show(struct device *dev,
					      struct device_attribute *attr,
					      char *buf)
{
	return snprintf(buf, PAGE_SIZE, board_sensor_temp);
}

static ssize_t thermal_board_sensor_temp_store(struct device *dev,
					       struct device_attribute *attr,
					       const char *buf, size_t len)
{
	snprintf(board_sensor_temp, sizeof(board_sensor_temp), buf);
	return len;
}

static DEVICE_ATTR(board_sensor_temp, 0664, thermal_board_sensor_temp_show,
		   thermal_board_sensor_temp_store);

static ssize_t thermal_board_sensor_second_temp_show(struct device *dev,
						     struct device_attribute *attr,
						     char *buf)
{
	return snprintf(buf, PAGE_SIZE, board_sensor_second_temp);
}

static ssize_t thermal_board_sensor_second_temp_store(struct device *dev,
						      struct device_attribute *attr,
						      const char *buf, size_t len)
{
	snprintf(board_sensor_second_temp, sizeof(board_sensor_second_temp), buf);
	return len;
}

static DEVICE_ATTR(board_sensor_second_temp, 0664,
		   thermal_board_sensor_second_temp_show,
		   thermal_board_sensor_second_temp_store);

static ssize_t thermal_boost_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, boost);
}

static ssize_t thermal_boost_store(struct device *dev,
				   struct device_attribute *attr,
				   const char *buf, size_t len)
{
	snprintf(boost, sizeof(boost), buf);
	return len;
}

static DEVICE_ATTR(boost, 0664, thermal_boost_show, thermal_boost_store);

static ssize_t thermal_charger_temp_show(struct device *dev,
					 struct device_attribute *attr,
					 char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&charger_temp));
}

static ssize_t thermal_charger_temp_store(struct device *dev,
					  struct device_attribute *attr,
					  const char *buf, size_t len)
{
	int val = -1;
	val = simple_strtol(buf, NULL, 10);
	atomic_set(&charger_temp, val);

	return len;
}

static DEVICE_ATTR(charger_temp, 0664, thermal_charger_temp_show,
		   thermal_charger_temp_store);

static ssize_t cpu_limits_show(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	return 0;
}

static ssize_t cpu_limits_store(struct device *dev,
				struct device_attribute *attr, const char *buf,
				size_t len)
{
	unsigned int cpu, max;

	if (sscanf(buf, "cpu%u %u", &cpu, &max) != 2) {
		pr_err("input param error, can not prase param\n");
		return -EINVAL;
	}

	cpu_limits_set_level(cpu, max);
	return len;
}
static DEVICE_ATTR(cpu_limits, 0664, cpu_limits_show, cpu_limits_store);

static ssize_t thermal_flash_state_show(struct device *dev,
					struct device_attribute *attr,
					char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&flash_state));
}

static ssize_t thermal_flash_state_store(struct device *dev,
					 struct device_attribute *attr,
					 const char *buf, size_t len)
{
	int val = -1;
	val = simple_strtol(buf, NULL, 10);
	atomic_set(&flash_state, val);

	return len;
}

static DEVICE_ATTR(flash_state, 0664, thermal_flash_state_show,
		   thermal_flash_state_store);

static ssize_t thermal_market_download_limit_show(struct device *dev,
						  struct device_attribute *attr,
						  char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n",
			atomic_read(&market_download_limit));
}

static ssize_t
thermal_market_download_limit_store(struct device *dev,
				    struct device_attribute *attr,
				    const char *buf, size_t len)
{
	int val = -1;
	val = simple_strtol(buf, NULL, 10);
	atomic_set(&market_download_limit, val);

	return len;
}

static DEVICE_ATTR(market_download_limit, 0664,
		   thermal_market_download_limit_show,
		   thermal_market_download_limit_store);

static ssize_t thermal_modem_limit_show(struct device *dev,
					struct device_attribute *attr,
					char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&modem_limit));
}

static ssize_t thermal_modem_limit_store(struct device *dev,
					 struct device_attribute *attr,
					 const char *buf, size_t len)
{
	int val = -1;
	val = simple_strtol(buf, NULL, 10);
	atomic_set(&modem_limit, val);

	return len;
}

static DEVICE_ATTR(modem_limit, 0664, thermal_modem_limit_show,
		   thermal_modem_limit_store);

static ssize_t thermal_poor_modem_limit_show(struct device *dev,
					     struct device_attribute *attr,
					     char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&poor_modem_limit));
}

static ssize_t thermal_poor_modem_limit_store(struct device *dev,
					      struct device_attribute *attr,
					      const char *buf, size_t len)
{
	int val = -1;
	val = simple_strtol(buf, NULL, 10);
	atomic_set(&poor_modem_limit, val);

	return len;
}

static DEVICE_ATTR(poor_modem_limit, 0664, thermal_poor_modem_limit_show,
		   thermal_poor_modem_limit_store);

static ssize_t thermal_sconfig_show(struct device *dev,
				    struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&sconfig));
}

static ssize_t thermal_sconfig_store(struct device *dev,
				     struct device_attribute *attr,
				     const char *buf, size_t len)
{
	int ret, val = -1;
	ret = kstrtoint(buf, 10, &val);
	atomic_set(&sconfig, val);

	if (ret)
		return ret;
	return len;
}

static DEVICE_ATTR(sconfig, 0664, thermal_sconfig_show, thermal_sconfig_store);

static ssize_t thermal_screen_state_show(struct device *dev,
					 struct device_attribute *attr,
					 char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", screen_state);
}
static DEVICE_ATTR(screen_state, 0664, thermal_screen_state_show, NULL);

static ssize_t thermal_temp_state_show(struct device *dev,
				       struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&temp_state));
}

static ssize_t thermal_temp_state_store(struct device *dev,
					struct device_attribute *attr,
					const char *buf, size_t len)
{
	int ret, val = -1;
	ret = kstrtoint(buf, 10, &val);
	atomic_set(&temp_state, val);

	if (ret)
		return ret;
	return len;
}

static DEVICE_ATTR(temp_state, 0664, thermal_temp_state_show,
		   thermal_temp_state_store);

static ssize_t thermal_usb_online_show(struct device *dev,
				       struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", usb_state.usb_online);
}
static DEVICE_ATTR(usb_online, 0664, thermal_usb_online_show, NULL);

static ssize_t thermal_wifi_limit_show(struct device *dev,
				       struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", atomic_read(&wifi_limit));
}

static ssize_t thermal_wifi_limit_store(struct device *dev,
					struct device_attribute *attr,
					const char *buf, size_t len)
{
	int val = -1;
	val = simple_strtol(buf, NULL, 10);
	atomic_set(&wifi_limit, val);

	return len;
}

static DEVICE_ATTR(wifi_limit, 0664, thermal_wifi_limit_show,
		   thermal_wifi_limit_store);

static struct attribute *nothing_thermal_dev_attr_group[] = {
	&dev_attr_balance_mode.attr,
	&dev_attr_board_sensor.attr,
	&dev_attr_board_sensor_temp.attr,
	&dev_attr_board_sensor_second_temp.attr,
	&dev_attr_boost.attr,
	&dev_attr_charger_temp.attr,
	&dev_attr_cpu_limits.attr,
	&dev_attr_flash_state.attr,
	&dev_attr_market_download_limit.attr,
	&dev_attr_modem_limit.attr,
	&dev_attr_poor_modem_limit.attr,
	&dev_attr_sconfig.attr,
	&dev_attr_screen_state.attr,
	&dev_attr_temp_state.attr,
	&dev_attr_usb_online.attr,
	&dev_attr_wifi_limit.attr,
	NULL
};

static void nothing_create_thermal_message_node(void)
{
	int ret = 0;
	struct class *cls = NULL;
	struct kernfs_node *class_sd = NULL;
	struct kernfs_node *thermal_sd = NULL;
	struct kernfs_node *sysfs_sd = NULL;
	struct kobject *kobj_tmp = NULL;
	struct subsys_private *cp = NULL;

	sysfs_sd = kernel_kobj->sd->parent;
	if (!sysfs_sd)
		return;

	class_sd = kernfs_find_and_get(sysfs_sd, "class");
	if (!class_sd)
		return;

	thermal_sd = kernfs_find_and_get(class_sd, "thermal");
	if (!thermal_sd)
		return;

	kobj_tmp = (struct kobject *)thermal_sd->priv;
	if (kobj_tmp) {
		cp = to_subsys_private(kobj_tmp);
		cls = cp->class;
	}

	if (!nothing_thermal_dev.class && cls) {
		nothing_thermal_dev.class = cls;
		nothing_thermal_dev.dev = device_create(nothing_thermal_dev.class, NULL,
						   'H', NULL, "thermal_message");
		if (!nothing_thermal_dev.dev) {
			pr_err("%s create device dev err\n", __func__);
			return;
		}

		nothing_thermal_dev.attrs.attrs = nothing_thermal_dev_attr_group;
		ret = sysfs_create_group(&nothing_thermal_dev.dev->kobj, &nothing_thermal_dev.attrs);
		if (ret) {
			pr_err("%s ERROR: Cannot create sysfs structure!:%d\n",
			       __func__, ret);
			return;
		}
	}
}

static void nothing_destroy_thermal_message_node(void)
{
	sysfs_remove_group(&nothing_thermal_dev.dev->kobj, &nothing_thermal_dev.attrs);
	if (nothing_thermal_dev.class != NULL) {
		device_destroy(nothing_thermal_dev.class, 'H');
		nothing_thermal_dev.class = NULL;
	}
}

#ifdef NOTHING_THERMAL_PANEL_NOTIFIER
static void nothing_thermal_panel_event(enum panel_event_notifier_tag tag,
		struct panel_event_notification *notif, void *pvt_data)
{
	if (!notif || notif->notif_data.early_trigger)
		return;

	switch (notif->notif_type) {
	case DRM_PANEL_EVENT_UNBLANK:
		screen_state = 1;
		break;
	case DRM_PANEL_EVENT_BLANK:
	case DRM_PANEL_EVENT_BLANK_LP:
		screen_state = 0;
		break;
	default:
		return;
	}

	if (screen_last_status != screen_state) {
		if (nothing_thermal_dev.dev)
			sysfs_notify(&nothing_thermal_dev.dev->kobj, NULL, "screen_state");
		screen_last_status = screen_state;
	}
}

/*
 * Find the panel from our own DT node (qcom,display-panels) and subscribe to
 * the DRM panel notifier. The panel may not be probed yet at
 * late_initcall time, so retry from a delayed work instead of relying on
 * dsi_display.c to push the panel to us.
 */
static void nothing_thermal_panel_reg_work(struct work_struct *work)
{
	struct device_node *np, *pnode;
	struct drm_panel *panel = ERR_PTR(-ENODEV);
	void *cookie;
	int i, count;

	if (panel_notifier_registered)
		return;

	np = of_find_node_by_name(NULL, "nothing-thermal-interface");
	if (!np) {
		pr_err("%s: nothing-thermal-interface node not found\n", __func__);
		return;
	}

	count = of_count_phandle_with_args(np, "qcom,display-panels", NULL);
	if (count <= 0) {
		pr_warn("%s: no qcom,display-panels, screen_state disabled\n",
			__func__);
		of_node_put(np);
		return;
	}

	for (i = 0; i < count; i++) {
		pnode = of_parse_phandle(np, "qcom,display-panels", i);
		if (!pnode)
			continue;
		panel = of_drm_find_panel(pnode);
		of_node_put(pnode);
		if (!IS_ERR(panel))
			break;
	}
	of_node_put(np);

	if (IS_ERR(panel)) {
		if (PTR_ERR(panel) == -EPROBE_DEFER &&
		    ++panel_reg_tries < PANEL_REG_MAX_TRIES) {
			schedule_delayed_work(&panel_reg_work,
					msecs_to_jiffies(PANEL_REG_RETRY_MS));
			return;
		}
		pr_err("%s: panel not found, rc=%ld\n", __func__, PTR_ERR(panel));
		return;
	}

	cookie = panel_event_notifier_register(PANEL_EVENT_NOTIFICATION_PRIMARY,
			PANEL_EVENT_NOTIFIER_CLIENT_THERMAL, panel,
			nothing_thermal_panel_event, NULL);
	if (IS_ERR(cookie)) {
		pr_err("%s: Failed to register panel event notifier, rc=%ld\n",
		       __func__, PTR_ERR(cookie));
		return;
	}

	panel_cookie = cookie;
	panel_notifier_registered = true;
	pr_info("%s: Registered DRM panel notifier\n", __func__);
}
#endif

static int usb_online_callback(struct notifier_block *nb, unsigned long val,
			       void *data)
{
	struct power_supply *psy = data;

	if (!strcmp(psy->desc->name, "usb"))
		schedule_work(&usb_state.usb_state_work);

	return NOTIFY_OK;
}

static void usb_online_work(struct work_struct *work)
{
	static struct power_supply *usb_psy;
	union power_supply_propval ret = { 0, };
	int err = 0;

	if (!usb_psy)
		usb_psy = power_supply_get_by_name("usb");

	if (usb_psy) {
		err = power_supply_get_property(usb_psy, POWER_SUPPLY_PROP_ONLINE,
						&ret);
		if (err) {
			pr_err("%s: usb online read error: %d\n", __func__, err);
			return;
		}
		usb_state.usb_online = ret.intval;
		if (nothing_thermal_dev.dev)
			sysfs_notify(&nothing_thermal_dev.dev->kobj, NULL, "usb_online");
	}
}

static int of_parse_thermal_message(void)
{
	struct device_node *np;

	np = of_find_node_by_name(NULL, "nothing-thermal-interface");
	if (!np)
		return -EINVAL;

	if (of_property_read_string(np, "board-sensor", &board_sensor))
		return -EINVAL;

	pr_info("%s board sensor: %s\n", __func__, board_sensor);

	return 0;
}

static int __init nothing_thermal_interface_init(void)
{
	int ret = 0;

	cpu_thermal_init();

	ret = of_parse_thermal_message();
	if (ret)
		pr_err("%s: Can not parse thermal message node: %d\n", __func__,
		       ret);

	nothing_create_thermal_message_node();

	INIT_WORK(&usb_state.usb_state_work, usb_online_work);
	usb_state.psy_nb.notifier_call = usb_online_callback;
	ret = power_supply_reg_notifier(&usb_state.psy_nb);
	if (ret < 0)
		pr_err("%s: usb online notifier registration failed err: %d\n",
		       __func__, ret);

#ifdef NOTHING_THERMAL_PANEL_NOTIFIER
	INIT_DELAYED_WORK(&panel_reg_work, nothing_thermal_panel_reg_work);
	schedule_delayed_work(&panel_reg_work, 0);
#endif

	return 0;
}
late_initcall(nothing_thermal_interface_init);

static void __exit nothing_thermal_interface_exit(void)
{
#ifdef NOTHING_THERMAL_PANEL_NOTIFIER
	cancel_delayed_work_sync(&panel_reg_work);
	if (panel_notifier_registered) {
		panel_event_notifier_unregister(panel_cookie);
		panel_cookie = NULL;
		panel_notifier_registered = false;
	}
#endif
	nothing_destroy_thermal_message_node();
	nothing_thermal_cpu_destroy();
}
module_exit(nothing_thermal_interface_exit);

MODULE_AUTHOR("Nothing kernel");
MODULE_DESCRIPTION("Nothing thermal control interface");
MODULE_LICENSE("GPL v2");