// SPDX-License-Identifier: GPL-2.0-only

#include "nothing_touch.h"

static struct nothing_touch_pdata *touch_pdata;
static struct nothing_touch *nothing_touch_device;
static bool board_ready;

static int nothing_touch_dev_open(struct inode *inode, struct file *file)
{
	struct nothing_touch *dev = NULL;
	int i = MINOR(inode->i_rdev);

	dev = nothing_touch_dev_get(i);
	if (!dev)
		return -ENOMEM;

	file->private_data = dev_get_drvdata(dev->dev);
	return 0;
}

static ssize_t nothing_touch_dev_read(struct file *file, char __user *buf,
				      size_t count, loff_t *pos)
{
	return 0;
}

static ssize_t nothing_touch_dev_write(struct file *file,
				       const char __user *buf, size_t count,
				       loff_t *pos)
{
	return 0;
}

static unsigned int nothing_touch_dev_poll(struct file *file, poll_table *wait)
{
	return 0;
}

static long nothing_touch_dev_ioctl(struct file *file, unsigned int cmd,
				    unsigned long arg)
{
	int ret = -EINVAL;
	int buf[MAX_BUF_SIZE] = { 0 };
	struct nothing_touch_pdata *pdata = file->private_data;
	void __user *argp = (void __user *)arg;
	struct nothing_touch_interface *touch_data = NULL;
	struct nothing_touch *dev;
	int user_cmd = _IOC_NR(cmd);

	if (!pdata || !pdata->device)
		return -ENODEV;
	dev = pdata->device;

	mutex_lock(&dev->mutex);
	if (copy_from_user(&buf, (int __user *)argp, sizeof(buf))) {
		mutex_unlock(&dev->mutex);
		return -EFAULT;
	}

	if (buf[0] < 0 || buf[0] > 1) {
		mutex_unlock(&dev->mutex);
		return -EINVAL;
	}

	touch_data = pdata->touch_data[buf[0]];
	if (!touch_data) {
		mutex_unlock(&dev->mutex);
		return -ENOMEM;
	}

	switch (user_cmd) {
	case SET_CUR_VALUE:
		if (touch_data->setModeValue) {
			buf[0] = touch_data->setModeValue(buf[1], buf[2]);
			ret = 0;
    	}
		break;
	case GET_CUR_VALUE:
	case GET_DEF_VALUE:
	case GET_MIN_VALUE:
	case GET_MAX_VALUE:
		if (touch_data->getModeValue)
			buf[0] = touch_data->getModeValue(buf[1], user_cmd);
		break;
	case RESET_MODE:
		if (touch_data->resetMode)
			buf[0] = touch_data->resetMode(buf[1]);
		break;
	case GET_MODE_VALUE:
		if (touch_data->getModeAll)
			ret = touch_data->getModeAll(buf[1], buf);
		break;
	case SET_LONG_VALUE:
		if (buf[2] < 0 || buf[2] > MAX_BUF_SIZE - 4) {
			mutex_unlock(&dev->mutex);
			return -EINVAL;
    	}
		if (touch_data->setModeLongValue)
			ret = touch_data->setModeLongValue(buf[1], buf[2], &buf[3]);
		break;
	default:
		ret = -EINVAL;
		break;
	}

	if (user_cmd == SET_CUR_VALUE || user_cmd == SET_LONG_VALUE ||
	    user_cmd == RESET_MODE) {
		touch_data->thp_cmd_buf[0] = user_cmd;
		touch_data->thp_cmd_buf[1] = buf[0];
		touch_data->thp_cmd_buf[2] = buf[1];
		touch_data->thp_cmd_size = 3;
		if (user_cmd != RESET_MODE) {
			touch_data->thp_cmd_buf[3] = buf[2];
			touch_data->thp_cmd_size = 4;
		}
		if (user_cmd == SET_LONG_VALUE) {
			memcpy(&touch_data->thp_cmd_buf[4], &buf[3],
			       sizeof(int) * buf[2]);
			touch_data->thp_cmd_size = 4 + buf[2];
		}
		sysfs_notify(&nothing_touch_device->dev->kobj, NULL,
			     "touch_thp_cmd");
	}

	if (ret >= 0)
		ret = copy_to_user((int __user *)argp, &buf, sizeof(buf));
	else
		pr_err("%s can't get data from touch driver\n", __func__);

	mutex_unlock(&dev->mutex);

	return ret;
}

static int nothing_touch_dev_release(struct inode *inode, struct file *file)
{
	return 0;
}

static const struct file_operations nothingtouch_dev_fops = {
	.owner = THIS_MODULE,
	.open = nothing_touch_dev_open,
	.read = nothing_touch_dev_read,
	.write = nothing_touch_dev_write,
	.poll = nothing_touch_dev_poll,
	.unlocked_ioctl = nothing_touch_dev_ioctl,
	.compat_ioctl = nothing_touch_dev_ioctl,
	.release = nothing_touch_dev_release,
	.llseek = no_llseek,
};

static struct nothing_touch nothing_touch_dev = {
	.misc_dev = {
		.minor = MISC_DYNAMIC_MINOR,
		.name = "nothing-touch",
		.fops = &nothingtouch_dev_fops,
		.parent = NULL,
	},
	.mutex = __MUTEX_INITIALIZER(nothing_touch_dev.mutex),
	.palm_mutex = __MUTEX_INITIALIZER(nothing_touch_dev.palm_mutex),
	.prox_mutex = __MUTEX_INITIALIZER(nothing_touch_dev.prox_mutex),
	.fod_press_status_mutex =
		__MUTEX_INITIALIZER(nothing_touch_dev.fod_press_status_mutex),
	.wait_queue =
		__WAIT_QUEUE_HEAD_INITIALIZER(nothing_touch_dev.wait_queue),
};

struct nothing_touch *nothing_touch_dev_get(int minor)
{
	if (nothing_touch_dev.misc_dev.minor == minor)
		return &nothing_touch_dev;
	else
		return NULL;
}

bool nothing_touch_ready(void)
{
	return board_ready;
}
EXPORT_SYMBOL_GPL(nothing_touch_ready);

struct class *get_nothing_touch_class(void)
{
	return nothing_touch_dev.class;
}
EXPORT_SYMBOL_GPL(get_nothing_touch_class);

struct device *get_nothing_touch_dev(void)
{
	return nothing_touch_dev.dev;
}
EXPORT_SYMBOL_GPL(get_nothing_touch_dev);

int nothingtouch_register_modedata(int touchId,
				   struct nothing_touch_interface *data)
{
	struct nothing_touch_interface *touch_data = NULL;

	if (!touch_pdata || touchId < 0 || touchId > 1)
		return -ENOMEM;

	touch_data = touch_pdata->touch_data[touchId];
	if (!touch_data)
		return -ENOMEM;

	mutex_lock(&nothing_touch_dev.mutex);

	if (data->setModeValue)
		touch_data->setModeValue = data->setModeValue;
	if (data->getModeValue)
		touch_data->getModeValue = data->getModeValue;
	if (data->resetMode)
		touch_data->resetMode = data->resetMode;
	if (data->getModeAll)
		touch_data->getModeAll = data->getModeAll;
	if (data->setModeLongValue)
		touch_data->setModeLongValue = data->setModeLongValue;
	if (data->palm_sensor_read)
		touch_data->palm_sensor_read = data->palm_sensor_read;
	if (data->palm_sensor_write)
		touch_data->palm_sensor_write = data->palm_sensor_write;
	if (data->prox_sensor_read)
		touch_data->prox_sensor_read = data->prox_sensor_read;
	if (data->prox_sensor_write)
		touch_data->prox_sensor_write = data->prox_sensor_write;
	if (data->panel_vendor_read)
		touch_data->panel_vendor_read = data->panel_vendor_read;
	if (data->panel_color_read)
		touch_data->panel_color_read = data->panel_color_read;
	if (data->panel_display_read)
		touch_data->panel_display_read = data->panel_display_read;
	if (data->touch_vendor_read)
		touch_data->touch_vendor_read = data->touch_vendor_read;
	if (data->get_touch_rx_num)
		touch_data->get_touch_rx_num = data->get_touch_rx_num;
	if (data->get_touch_tx_num)
		touch_data->get_touch_tx_num = data->get_touch_tx_num;
	if (data->get_touch_x_resolution)
		touch_data->get_touch_x_resolution =
			data->get_touch_x_resolution;
	if (data->get_touch_y_resolution)
		touch_data->get_touch_y_resolution =
			data->get_touch_y_resolution;

	mutex_unlock(&nothing_touch_dev.mutex);

	return 0;
}
EXPORT_SYMBOL_GPL(nothingtouch_register_modedata);

int update_palm_sensor_value(int value)
{
	mutex_lock(&nothing_touch_dev.palm_mutex);

	if (!touch_pdata) {
		mutex_unlock(&nothing_touch_dev.palm_mutex);
		return -ENODEV;
	}

	if (value != touch_pdata->palm_value) {
		touch_pdata->palm_value = value;
		touch_pdata->palm_changed = true;
		sysfs_notify(&nothing_touch_dev.dev->kobj, NULL,
			     "palm_sensor");
	}

	mutex_unlock(&nothing_touch_dev.palm_mutex);
	return 0;
}
EXPORT_SYMBOL_GPL(update_palm_sensor_value);

static ssize_t palm_sensor_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct nothing_touch_pdata *pdata = dev_get_drvdata(dev);

	pdata->palm_changed = false;

	return snprintf(buf, PAGE_SIZE, "%d\n", pdata->palm_value);
}

static ssize_t palm_sensor_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf, size_t count)
{
	unsigned int input;
	struct nothing_touch_pdata *pdata = dev_get_drvdata(dev);

	if (sscanf(buf, "%d", &input) < 0)
		return -EINVAL;

	if (pdata->touch_data[0]->palm_sensor_write)
		pdata->touch_data[0]->palm_sensor_write(!!input);
	else
		pr_err("%s has not implement\n", __func__);

	return count;
}

int update_prox_sensor_value(int value)
{
	mutex_lock(&nothing_touch_dev.prox_mutex);

	if (!touch_pdata) {
		mutex_unlock(&nothing_touch_dev.prox_mutex);
		return -ENODEV;
	}

	if (value != touch_pdata->prox_value) {
		touch_pdata->prox_value = value;
		touch_pdata->prox_changed = true;
		sysfs_notify(&nothing_touch_dev.dev->kobj, NULL,
			     "prox_sensor");
	}

	mutex_unlock(&nothing_touch_dev.prox_mutex);
	return 0;
}
EXPORT_SYMBOL_GPL(update_prox_sensor_value);

static ssize_t prox_sensor_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct nothing_touch_pdata *pdata = dev_get_drvdata(dev);

	pdata->prox_changed = false;

	return snprintf(buf, PAGE_SIZE, "%d\n", pdata->prox_changed);
}

static ssize_t prox_sensor_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf, size_t count)
{
	unsigned int input;
	struct nothing_touch_pdata *pdata = dev_get_drvdata(dev);

	if (sscanf(buf, "%d", &input) < 0)
		return -EINVAL;

	if (pdata->touch_data[0]->prox_sensor_write)
		pdata->touch_data[0]->prox_sensor_write(!!input);
	else
		pr_err("%s has not implement\n", __func__);

	return count;
}

static ssize_t panel_vendor_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	struct nothing_touch_pdata *pdata = dev_get_drvdata(dev);

	if (pdata->touch_data[0]->panel_vendor_read)
		return snprintf(buf, PAGE_SIZE, "%c",
				pdata->touch_data[0]->panel_vendor_read());
	else
		return 0;
}

static ssize_t panel_color_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	struct nothing_touch_pdata *pdata = dev_get_drvdata(dev);

	if (pdata->touch_data[0]->panel_color_read)
		return snprintf(buf, PAGE_SIZE, "%c",
				pdata->touch_data[0]->panel_color_read());
	else
		return 0;
}

static ssize_t panel_display_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	struct nothing_touch_pdata *pdata = dev_get_drvdata(dev);

	if (pdata->touch_data[0]->panel_display_read)
		return snprintf(buf, PAGE_SIZE, "%c",
				pdata->touch_data[0]->panel_display_read());
	else
		return 0;
}

static ssize_t touch_vendor_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	struct nothing_touch_pdata *pdata = dev_get_drvdata(dev);

	if (pdata->touch_data[0]->touch_vendor_read)
		return snprintf(buf, PAGE_SIZE, "%c",
				pdata->touch_data[0]->touch_vendor_read());
	else
		return 0;
}

static ssize_t thp_cmd_status_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	struct nothing_touch_interface *touch_data = NULL;
	int size;

	mutex_lock(&nothing_touch_dev.mutex);
	if (!touch_pdata) {
		mutex_unlock(&nothing_touch_dev.mutex);
		return -ENOMEM;
	}
	touch_data = touch_pdata->touch_data[0];
	size = touch_data->thp_cmd_size * sizeof(int);
	memcpy(buf, touch_data->thp_cmd_buf, size);
	mutex_unlock(&nothing_touch_dev.mutex);
	return size;
}

static ssize_t thp_cmd_status_store(struct device *dev,
				    struct device_attribute *attr,
				    const char *buf, size_t count)
{
	struct nothing_touch_interface *touch_data = NULL;
	unsigned int input[MAX_BUF_SIZE];
	const char *p = buf;
	bool new_data = false;
	int para_cnt = 0;
	int i = 0;

	if (!touch_pdata)
		return -ENOMEM;
	touch_data = touch_pdata->touch_data[0];

	memset(input, 0x00, sizeof(int) * MAX_BUF_SIZE);

	for (p = buf; *p != '\0'; p++) {
		if (*p >= '0' && *p <= '9') {
			input[i] = input[i] * 10 + (*p - '0');
			if (!new_data) {
				new_data = true;
				para_cnt++;
			}
		} else if (*p == ' ') {
			if (new_data) {
				if (++i >= MAX_BUF_SIZE)
					break;
				new_data = false;
			}
		} else {
			break;
		}
	}

	memcpy(touch_data->thp_cmd_buf, input, sizeof(int) * para_cnt);
	touch_data->thp_cmd_size = para_cnt;
	sysfs_notify(&nothing_touch_device->dev->kobj, NULL, "touch_thp_cmd");

	return count;
}

#define THP_THRESHOLD_RW(_name, _field, _notify)			\
static ssize_t thp_##_name##_show(struct device *dev,			\
				  struct device_attribute *attr, char *buf) \
{									\
	struct nothing_touch_interface *touch_data = NULL;		\
									\
	if (!touch_pdata)						\
		return -ENOMEM;						\
	touch_data = touch_pdata->touch_data[0];			\
	return snprintf(buf, PAGE_SIZE, "%d\n", touch_data->_field);	\
}									\
static ssize_t thp_##_name##_store(struct device *dev,			\
				   struct device_attribute *attr,	\
				   const char *buf, size_t count)	\
{									\
	struct nothing_touch_interface *touch_data = NULL;		\
	unsigned int input;						\
									\
	if (!touch_pdata)						\
		return -ENOMEM;						\
	touch_data = touch_pdata->touch_data[0];			\
	if (sscanf(buf, "%d", &input) < 0)				\
		return -EINVAL;						\
	touch_data->_field = input;					\
	sysfs_notify(&nothing_touch_dev.dev->kobj, NULL, _notify);	\
	return count;							\
}

THP_THRESHOLD_RW(downthreshold, thp_downthreshold, "touch_thp_downthd")
THP_THRESHOLD_RW(upthreshold, thp_upthreshold, "touch_thp_upthd")
THP_THRESHOLD_RW(movethreshold, thp_movethreshold, "touch_thp_movethd")
THP_THRESHOLD_RW(islandthreshold, thp_islandthreshold, "touch_thp_islandthd")
THP_THRESHOLD_RW(smooth, thp_smooth, "touch_thp_smooth")
THP_THRESHOLD_RW(dump_raw, thp_dump_raw, "touch_thp_dump")
THP_THRESHOLD_RW(noisefilter, thp_noisefilter, "touch_thp_noisefilter")

int nothing_touch_set_suspend_state(int state)
{
	if (!touch_pdata)
		return -ENODEV;
	touch_pdata->suspend_state = state;

	sysfs_notify(&nothing_touch_dev.dev->kobj, NULL, "suspend_state");

	return 0;
}
EXPORT_SYMBOL_GPL(nothing_touch_set_suspend_state);

static ssize_t nothing_touch_suspend_state(struct device *dev,
					   struct device_attribute *attr,
					   char *buf)
{
	if (!touch_pdata)
		return -ENODEV;
	return snprintf(buf, PAGE_SIZE, "%d\n", touch_pdata->suspend_state);
}

int update_fod_press_status(int value)
{
	mutex_lock(&nothing_touch_dev.fod_press_status_mutex);

	if (!touch_pdata) {
		mutex_unlock(&nothing_touch_dev.fod_press_status_mutex);
		return -ENODEV;
	}

	if (value != touch_pdata->fod_press_status_value) {
		touch_pdata->fod_press_status_value = value;
		sysfs_notify(&nothing_touch_dev.dev->kobj, NULL,
			     "fod_press_status");
	}

	mutex_unlock(&nothing_touch_dev.fod_press_status_mutex);
	return 0;
}
EXPORT_SYMBOL_GPL(update_fod_press_status);

static ssize_t fod_press_status_show(struct device *dev,
				     struct device_attribute *attr, char *buf)
{
	struct nothing_touch_pdata *pdata = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%d\n", pdata->fod_press_status_value);
}

static DEVICE_ATTR(touch_thp_cmd, (S_IRUGO | S_IWUSR | S_IWGRP),
		   thp_cmd_status_show, thp_cmd_status_store);

static DEVICE_ATTR(touch_thp_downthd, (S_IRUGO | S_IWUSR | S_IWGRP),
		   thp_downthreshold_show, thp_downthreshold_store);

static DEVICE_ATTR(touch_thp_upthd, (S_IRUGO | S_IWUSR | S_IWGRP),
		   thp_upthreshold_show, thp_upthreshold_store);

static DEVICE_ATTR(touch_thp_movethd, (S_IRUGO | S_IWUSR | S_IWGRP),
		   thp_movethreshold_show, thp_movethreshold_store);

static DEVICE_ATTR(touch_thp_islandthd, (S_IRUGO | S_IWUSR | S_IWGRP),
		   thp_islandthreshold_show, thp_islandthreshold_store);

static DEVICE_ATTR(touch_thp_smooth, (S_IRUGO | S_IWUSR | S_IWGRP),
		   thp_smooth_show, thp_smooth_store);

static DEVICE_ATTR(touch_thp_dump, (S_IRUGO | S_IWUSR | S_IWGRP),
		   thp_dump_raw_show, thp_dump_raw_store);

static DEVICE_ATTR(touch_thp_noisefilter, (S_IRUGO | S_IWUSR | S_IWGRP),
		   thp_noisefilter_show, thp_noisefilter_store);

static DEVICE_ATTR(palm_sensor, (S_IRUGO | S_IWUSR | S_IWGRP),
		   palm_sensor_show, palm_sensor_store);

static DEVICE_ATTR(prox_sensor, (S_IRUGO | S_IWUSR | S_IWGRP),
		   prox_sensor_show, prox_sensor_store);

static DEVICE_ATTR(panel_vendor, (S_IRUGO), panel_vendor_show, NULL);

static DEVICE_ATTR(panel_color, (S_IRUGO), panel_color_show, NULL);

static DEVICE_ATTR(panel_display, (S_IRUGO), panel_display_show, NULL);

static DEVICE_ATTR(touch_vendor, (S_IRUGO), touch_vendor_show, NULL);

static DEVICE_ATTR(suspend_state, 0644, nothing_touch_suspend_state, NULL);

static DEVICE_ATTR(fod_press_status, (0664), fod_press_status_show, NULL);

static struct attribute *touch_attr_group[] = {
	&dev_attr_touch_thp_cmd.attr,
	&dev_attr_touch_thp_downthd.attr,
	&dev_attr_touch_thp_upthd.attr,
	&dev_attr_touch_thp_movethd.attr,
	&dev_attr_touch_thp_islandthd.attr,
	&dev_attr_touch_thp_smooth.attr,
	&dev_attr_touch_thp_dump.attr,
	&dev_attr_touch_thp_noisefilter.attr,
	&dev_attr_palm_sensor.attr,
	&dev_attr_prox_sensor.attr,
	&dev_attr_panel_vendor.attr,
	&dev_attr_panel_color.attr,
	&dev_attr_panel_display.attr,
	&dev_attr_touch_vendor.attr,
	&dev_attr_suspend_state.attr,
	&dev_attr_fod_press_status.attr,
	NULL,
};

static void *event_start(struct seq_file *m, loff_t *p)
{
	int pos = 0;
	struct last_touch_event *event;

	if (!touch_pdata || !touch_pdata->last_touch_events)
		return NULL;

	event = touch_pdata->last_touch_events;
	if (*p >= LAST_TOUCH_EVENTS_MAX)
		return NULL;

	pos = (event->head + *p) & (LAST_TOUCH_EVENTS_MAX - 1);

	return event->touch_event_buf + pos;
}

static void *event_next(struct seq_file *m, void *v, loff_t *p)
{
	int pos = 0;
	struct last_touch_event *event;

	if (!touch_pdata || !touch_pdata->last_touch_events)
		return NULL;

	event = touch_pdata->last_touch_events;
	if (++*p >= LAST_TOUCH_EVENTS_MAX)
		return NULL;

	pos = (event->head + *p) & (LAST_TOUCH_EVENTS_MAX - 1);

	return event->touch_event_buf + pos;
}

static int32_t event_show(struct seq_file *m, void *v)
{
	struct touch_event *event_info;
	struct rtc_time tm;

	event_info = (struct touch_event *)v;

	if (event_info->state == EVENT_INIT)
		return 0;

	rtc_time64_to_tm(event_info->touch_time.tv_sec, &tm);
	seq_printf(m, "%d-%02d-%02d %02d:%02d:%02d.%09lu UTC Finger (%2d) %s\n",
		   tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
		   tm.tm_min, tm.tm_sec, event_info->touch_time.tv_nsec,
		   event_info->slot,
		   event_info->state == EVENT_DOWN ? "P" : "R");

	return 0;
}

static void event_stop(struct seq_file *m, void *v)
{
	return;
}

static const struct seq_operations last_touch_events_seq_ops = {
	.start = event_start,
	.next = event_next,
	.stop = event_stop,
	.show = event_show,
};

static int32_t last_touch_events_open(struct inode *inode, struct file *file)
{
	return seq_open(file, &last_touch_events_seq_ops);
}

void last_touch_events_collect(int slot, int state)
{
	struct touch_event *event_info;
	struct last_touch_event *event;
	static int event_state[MAX_TOUCH_ID] = { 0 };

	if (!touch_pdata || !touch_pdata->last_touch_events ||
	    slot >= MAX_TOUCH_ID || event_state[slot] == state)
		return;
	event_state[slot] = state;
	event = touch_pdata->last_touch_events;

	event_info = &event->touch_event_buf[event->head];
	event_info->state = !!state ? EVENT_DOWN : EVENT_UP;
	event_info->slot = slot;
	ktime_get_real_ts64(&event_info->touch_time);
	event->head++;
	event->head &= LAST_TOUCH_EVENTS_MAX - 1;
}
EXPORT_SYMBOL_GPL(last_touch_events_collect);

static struct proc_ops last_touch_events_ops = {
	.proc_open = last_touch_events_open,
	.proc_read = seq_read,
	.proc_lseek = seq_lseek,
	.proc_release = seq_release,
};

static int __init nothing_touch_init(void)
{
	int ret = 0;
	struct nothing_touch_pdata *pdata;

	pdata = kzalloc(sizeof(*pdata), GFP_KERNEL);
	if (!pdata)
		return -ENOMEM;

	ret = misc_register(&nothing_touch_dev.misc_dev);
	if (ret) {
		pr_err("%s create misc device err:%d\n", __func__, ret);
		goto err_misc;
	}

	nothing_touch_device = &nothing_touch_dev;
	if (!nothing_touch_dev.class)
		nothing_touch_dev.class =
			class_create(THIS_MODULE, "nothing_touch");

	if (!nothing_touch_dev.class) {
		ret = -ENODEV;
		goto err_class;
	}

	nothing_touch_dev.dev = device_create(nothing_touch_dev.class, NULL,
					      'T', NULL, "touch_dev");
	if (!nothing_touch_dev.dev) {
		ret = -ENODEV;
		goto err_device;
	}

	pdata->touch_data[0] = kzalloc(sizeof(struct nothing_touch_interface),
				       GFP_KERNEL);
	pdata->touch_data[1] = kzalloc(sizeof(struct nothing_touch_interface),
				       GFP_KERNEL);
	pdata->last_touch_events = kzalloc(sizeof(struct last_touch_event),
					   GFP_KERNEL);
	if (!pdata->touch_data[0] || !pdata->touch_data[1] ||
	    !pdata->last_touch_events) {
		ret = -ENOMEM;
		goto err_mem;
	}

	pdata->device = &nothing_touch_dev;
	dev_set_drvdata(nothing_touch_dev.dev, pdata);
	touch_pdata = pdata;

	nothing_touch_dev.attrs.attrs = touch_attr_group;
	ret = sysfs_create_group(&nothing_touch_dev.dev->kobj,
				 &nothing_touch_dev.attrs);
	if (ret) {
		pr_err("%s ERROR: Cannot create sysfs structure!:%d\n",
		       __func__, ret);
		ret = -ENODEV;
		goto err_mem;
	}

	pdata->last_touch_events_proc = proc_create(
		"last_touch_events", 0644, NULL, &last_touch_events_ops);

	board_ready = true;
	pr_info("%s: Nothing touch board ready\n", __func__);

	return 0;

err_mem:
	if (pdata->touch_data[0])
		kfree(pdata->touch_data[0]);
	if (pdata->touch_data[1])
		kfree(pdata->touch_data[1]);
	if (pdata->last_touch_events)
		kfree(pdata->last_touch_events);
	device_destroy(nothing_touch_dev.class, 'T');
err_device:
	class_destroy(nothing_touch_dev.class);
	nothing_touch_dev.class = NULL;
err_class:
	misc_deregister(&nothing_touch_dev.misc_dev);
err_misc:
	kfree(pdata);
	return ret;
}

static void __exit nothing_touch_exit(void)
{
	proc_remove(touch_pdata->last_touch_events_proc);
	sysfs_remove_group(&nothing_touch_dev.dev->kobj,
			   &nothing_touch_dev.attrs);
	device_destroy(nothing_touch_dev.class, 'T');
	class_destroy(nothing_touch_dev.class);
	nothing_touch_dev.class = NULL;
	misc_deregister(&nothing_touch_dev.misc_dev);

	kfree(touch_pdata->touch_data[0]);
	kfree(touch_pdata->touch_data[1]);
	kfree(touch_pdata->last_touch_events);
	kfree(touch_pdata);
}

MODULE_DESCRIPTION("Nothing Touch Board");
MODULE_LICENSE("GPL");

module_init(nothing_touch_init);
module_exit(nothing_touch_exit);
