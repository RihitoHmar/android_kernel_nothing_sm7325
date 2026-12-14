// SPDX-License-Identifier: GPL-2.0-only

#include <linux/version.h>
#include <linux/rtc.h>
#include <linux/timekeeping.h>
#include "nothing_touch.h"

#define NT_MISC_NAME	"nothing-touch"
#define NT_CLASS_NAME	"touch"
#define NT_DEVICE_NAME	"touch_dev"
#define NT_PROC_NAME	"last_touch_events"

#define NT_BUF		NOTHING_TOUCH_MAX_BUF_SIZE
#define NT_RAW_SIZE	(PAGE_SIZE * 12)

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
#define nt_class_create(name)	class_create(name)
#else
#define nt_class_create(name)	class_create(THIS_MODULE, name)
#endif

static struct nothing_touch_interface nt_iface[2];
static struct nothing_last_touch_event nt_events;
static bool nt_ready;

static struct nothing_touch nt_dev = {
	.misc_dev = {
		.minor = MISC_DYNAMIC_MINOR,
		.name = NT_MISC_NAME,
	},
	.mutex = __MUTEX_INITIALIZER(nt_dev.mutex),
	.palm_mutex = __MUTEX_INITIALIZER(nt_dev.palm_mutex),
	.prox_mutex = __MUTEX_INITIALIZER(nt_dev.prox_mutex),
	.gesture_single_tap_mutex =
		__MUTEX_INITIALIZER(nt_dev.gesture_single_tap_mutex),
	.gesture_double_tap_mutex =
		__MUTEX_INITIALIZER(nt_dev.gesture_double_tap_mutex),
	.fod_press_status_mutex =
		__MUTEX_INITIALIZER(nt_dev.fod_press_status_mutex),
	.wait_queue = __WAIT_QUEUE_HEAD_INITIALIZER(nt_dev.wait_queue),
};

static struct nothing_touch_pdata nt_pdata = {
	.device = &nt_dev,
	.touch_data = { &nt_iface[0], &nt_iface[1] },
	.raw_lock = __SPIN_LOCK_UNLOCKED(nt_pdata.raw_lock),
	.last_touch_events = &nt_events,
};

static void nt_notify(const char *name)
{
	if (nt_dev.dev)
		sysfs_notify(&nt_dev.dev->kobj, NULL, name);
}

static void nt_notify_cmd(struct nothing_touch_interface *td, int size)
{
	td->thp_cmd_size = size;
	nt_notify("touch_thp_cmd");
}

static void nt_raw_free(void)
{
	int i;

	kfree(nt_pdata.raw_data);
	nt_pdata.raw_data = NULL;
	for (i = 0; i < NOTHING_TOUCH_RAW_BUF_NUM; i++) {
		kfree(nt_pdata.raw_buf[i]);
		nt_pdata.raw_buf[i] = NULL;
	}
}

/* caller holds nt_dev.mutex */
static int nt_raw_alloc(void)
{
	unsigned int *data;
	int i;

	if (nt_pdata.raw_data)
		return 0;

	for (i = 0; i < NOTHING_TOUCH_RAW_BUF_NUM; i++) {
		nt_pdata.raw_buf[i] = kzalloc(NT_RAW_SIZE, GFP_KERNEL);
		if (!nt_pdata.raw_buf[i])
			goto err;
	}
	data = kzalloc(NT_RAW_SIZE, GFP_KERNEL);
	if (!data)
		goto err;

	nt_pdata.raw_head = 0;
	nt_pdata.raw_tail = 0;
	nt_pdata.raw_len = 0;
	nt_pdata.phy_base = virt_to_phys(data);
	nt_pdata.raw_data = data;
	return 0;
err:
	nt_raw_free();
	return -ENOMEM;
}

struct nothing_touch *nothing_touch_dev_get(int minor)
{
	if (nt_dev.misc_dev.minor == minor)
		return &nt_dev;
	return NULL;
}
EXPORT_SYMBOL_GPL(nothing_touch_dev_get);

static int nt_open(struct inode *inode, struct file *file)
{
	if (!nothing_touch_dev_get(iminor(inode)))
		return -ENODEV;

	file->private_data = &nt_pdata;
	return 0;
}

static int nt_release(struct inode *inode, struct file *file)
{
	return 0;
}

static ssize_t nt_read(struct file *file, char __user *buf, size_t count,
		       loff_t *pos)
{
	return 0;
}

static ssize_t nt_write(struct file *file, const char __user *buf,
			size_t count, loff_t *pos)
{
	return 0;
}

static __poll_t nt_poll(struct file *file, poll_table *wait)
{
	return 0;
}

static long nt_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct nothing_touch_pdata *pdata = file->private_data;
	void __user *argp = (void __user *)arg;
	struct nothing_touch_interface *td;
	int buf[NT_BUF] = { 0 };
	int user_cmd = _IOC_NR(cmd);
	int touch_id, len;
	long ret = 0;

	if (!pdata)
		return -ENODEV;

	if (copy_from_user(buf, argp, sizeof(buf)))
		return -EFAULT;

	touch_id = buf[0];
	if (touch_id < 0 || touch_id > 1) {
		pr_err("%s: invalid touch id %d\n", __func__, touch_id);
		return -EINVAL;
	}
	td = pdata->touch_data[touch_id];

	pr_debug("%s: cmd:%d touchId:%d mode:%d value:%d\n", __func__,
		 user_cmd, touch_id, buf[1], buf[2]);

	mutex_lock(&nt_dev.mutex);

	switch (user_cmd) {
	case GET_CUR_VALUE:
	case GET_DEF_VALUE:
	case GET_MIN_VALUE:
	case GET_MAX_VALUE:
		if (td->getModeValue)
			buf[0] = td->getModeValue(buf[1], user_cmd);
		break;

	case SET_CUR_VALUE:
		if (td->setModeValue)
			buf[0] = td->setModeValue(buf[1], buf[2]);
		td->thp_cmd_buf[0] = user_cmd;
		td->thp_cmd_buf[1] = touch_id;
		td->thp_cmd_buf[2] = buf[1];
		td->thp_cmd_buf[3] = buf[2];
		nt_notify_cmd(td, 4);
		break;

	case SET_LONG_VALUE:
		len = buf[2];

		if (len < 0 || len > NT_BUF - 4) {
			ret = -EINVAL;
			break;
		}
		if (td->setModeLongValue)
			ret = td->setModeLongValue(buf[1], len, &buf[3]);
		td->thp_cmd_buf[0] = user_cmd;
		td->thp_cmd_buf[1] = touch_id;
		td->thp_cmd_buf[2] = buf[1];
		td->thp_cmd_buf[3] = len;
		memcpy(&td->thp_cmd_buf[4], &buf[3], sizeof(int) * len);
		nt_notify_cmd(td, 4 + len);
		break;

	case RESET_MODE:
		if (td->resetMode)
			buf[0] = td->resetMode(buf[1]);
		td->thp_cmd_buf[0] = user_cmd;
		td->thp_cmd_buf[1] = touch_id;
		td->thp_cmd_buf[2] = buf[1];
		nt_notify_cmd(td, 3);
		break;

	case GET_MODE_VALUE:
		if (td->getModeAll)
			ret = td->getModeAll(buf[1], buf);
		break;

	default:
		pr_err("%s: unsupported cmd %d\n", __func__, user_cmd);
		ret = -EINVAL;
		break;
	}

	if (ret >= 0)
		ret = copy_to_user(argp, buf, sizeof(buf)) ? -EFAULT : 0;
	else
		pr_err("%s: cmd %d failed: %ld\n", __func__, user_cmd, ret);

	mutex_unlock(&nt_dev.mutex);
	return ret;
}

static int nt_mmap(struct file *file, struct vm_area_struct *vma)
{
	struct nothing_touch_pdata *pdata = file->private_data;
	unsigned long size = vma->vm_end - vma->vm_start;
	unsigned long off = vma->vm_pgoff << PAGE_SHIFT;
	int ret;

	if (!pdata)
		return -ENODEV;

	mutex_lock(&nt_dev.mutex);
	ret = nt_raw_alloc();
	mutex_unlock(&nt_dev.mutex);
	if (ret)
		return ret;

	if (off >= NT_RAW_SIZE || size > NT_RAW_SIZE - off)
		return -EINVAL;

	if (remap_pfn_range(vma, vma->vm_start,
			    (pdata->phy_base + off) >> PAGE_SHIFT, size,
			    vma->vm_page_prot))
		return -EAGAIN;

	return 0;
}

static const struct file_operations nt_fops = {
	.owner		= THIS_MODULE,
	.open		= nt_open,
	.read		= nt_read,
	.write		= nt_write,
	.poll		= nt_poll,
	.mmap		= nt_mmap,
	.unlocked_ioctl	= nt_ioctl,
	.compat_ioctl	= nt_ioctl,
	.release	= nt_release,
	.llseek		= noop_llseek,
};

struct class *get_nothing_touch_class(void)
{
	return nt_dev.class;
}
EXPORT_SYMBOL_GPL(get_nothing_touch_class);

struct device *get_nothing_touch_dev(void)
{
	return nt_dev.dev;
}
EXPORT_SYMBOL_GPL(get_nothing_touch_dev);

bool nothing_touch_ready(void)
{
	return nt_ready;
}
EXPORT_SYMBOL_GPL(nothing_touch_ready);

int nothingtouch_register_modedata(int touch_id,
				   struct nothing_touch_interface *data)
{
	struct nothing_touch_interface *td;

	if (!data || touch_id < 0 || touch_id > 1)
		return -EINVAL;

	td = nt_pdata.touch_data[touch_id];

	mutex_lock(&nt_dev.mutex);

#define NT_COPY_CB(f)	do { if (data->f) td->f = data->f; } while (0)
	NT_COPY_CB(setModeValue);
	NT_COPY_CB(setModeLongValue);
	NT_COPY_CB(getModeValue);
	NT_COPY_CB(getModeAll);
	NT_COPY_CB(resetMode);
	NT_COPY_CB(prox_sensor_read);
	NT_COPY_CB(prox_sensor_write);
	NT_COPY_CB(palm_sensor_read);
	NT_COPY_CB(palm_sensor_write);
	NT_COPY_CB(get_touch_rx_num);
	NT_COPY_CB(get_touch_tx_num);
	NT_COPY_CB(get_touch_x_resolution);
	NT_COPY_CB(get_touch_y_resolution);
	NT_COPY_CB(get_touch_super_resolution_factor);
	NT_COPY_CB(enable_touch_raw);
	NT_COPY_CB(enable_clicktouch_raw);
	NT_COPY_CB(enable_touch_delta);
	NT_COPY_CB(panel_vendor_read);
	NT_COPY_CB(panel_color_read);
	NT_COPY_CB(panel_display_read);
	NT_COPY_CB(touch_vendor_read);
#undef NT_COPY_CB

	mutex_unlock(&nt_dev.mutex);
	pr_info("%s: touch %d registered\n", __func__, touch_id);
	return 0;
}
EXPORT_SYMBOL_GPL(nothingtouch_register_modedata);

int nothing_touch_set_suspend_state(int state)
{
	if (!nt_ready)
		return -ENODEV;

	nt_pdata.suspend_state = state;
	nt_notify("suspend_state");
	return 0;
}
EXPORT_SYMBOL_GPL(nothing_touch_set_suspend_state);

int update_palm_sensor_value(int value)
{
	if (!nt_ready)
		return -ENODEV;

	mutex_lock(&nt_dev.palm_mutex);
	if (value != nt_pdata.palm_value) {
		pr_info("%s: value:%d\n", __func__, value);
		nt_pdata.palm_value = value;
		nt_pdata.palm_changed = true;
		nt_notify("palm_sensor");
	}
	mutex_unlock(&nt_dev.palm_mutex);
	return 0;
}
EXPORT_SYMBOL_GPL(update_palm_sensor_value);

int update_prox_sensor_value(int value)
{
	if (!nt_ready)
		return -ENODEV;

	mutex_lock(&nt_dev.prox_mutex);
	if (value != nt_pdata.prox_value) {
		pr_info("%s: value:%d\n", __func__, value);
		nt_pdata.prox_value = value;
		nt_pdata.prox_changed = true;
		nt_notify("prox_sensor");
	}
	mutex_unlock(&nt_dev.prox_mutex);
	return 0;
}
EXPORT_SYMBOL_GPL(update_prox_sensor_value);

int update_fod_press_status(int value)
{
	if (!nt_ready)
		return -ENODEV;

	mutex_lock(&nt_dev.fod_press_status_mutex);
	if (value != nt_pdata.fod_press_status_value) {
		pr_info("%s: value:%d\n", __func__, value);
		nt_pdata.fod_press_status_value = value;
		nt_notify("fod_press_status");
	}
	mutex_unlock(&nt_dev.fod_press_status_mutex);
	return 0;
}
EXPORT_SYMBOL_GPL(update_fod_press_status);

int notify_gesture_single_tap(void)
{
	if (!nt_ready)
		return -ENODEV;

	mutex_lock(&nt_dev.gesture_single_tap_mutex);
	nt_notify("gesture_single_tap_state");
	mutex_unlock(&nt_dev.gesture_single_tap_mutex);
	return 0;
}
EXPORT_SYMBOL_GPL(notify_gesture_single_tap);

int notify_gesture_double_tap(void)
{
	if (!nt_ready)
		return -ENODEV;

	mutex_lock(&nt_dev.gesture_double_tap_mutex);
	nt_notify("gesture_double_tap_state");
	mutex_unlock(&nt_dev.gesture_double_tap_mutex);
	return 0;
}
EXPORT_SYMBOL_GPL(notify_gesture_double_tap);

int copy_touch_rawdata(char *raw_base, int len)
{
	if (!nt_ready || !nt_pdata.raw_data)
		return -ENODEV;
	if (!raw_base || len < 0 || len > NT_RAW_SIZE)
		return -EINVAL;

	memcpy(nt_pdata.raw_buf[nt_pdata.raw_tail], raw_base, len);
	nt_pdata.raw_len = len;

	spin_lock(&nt_pdata.raw_lock);
	nt_pdata.raw_tail = (nt_pdata.raw_tail + 1) % NOTHING_TOUCH_RAW_BUF_NUM;
	spin_unlock(&nt_pdata.raw_lock);
	return 0;
}
EXPORT_SYMBOL_GPL(copy_touch_rawdata);

int update_touch_rawdata(void)
{
	if (!nt_ready)
		return -ENODEV;

	nt_notify("update_rawdata");
	return 0;
}
EXPORT_SYMBOL_GPL(update_touch_rawdata);

int update_clicktouch_raw(void)
{
	if (!nt_ready)
		return -ENODEV;

	nt_notify("clicktouch_raw");
	return 0;
}
EXPORT_SYMBOL_GPL(update_clicktouch_raw);

void last_touch_events_collect(int slot, int state)
{
	static int event_state[NOTHING_TOUCH_MAX_TOUCH_ID];
	struct nothing_last_touch_event *ev = &nt_events;
	struct nothing_touch_event *info;

	if (slot < 0 || slot >= NOTHING_TOUCH_MAX_TOUCH_ID)
		return;

	state = !!state;
	if (event_state[slot] == state)
		return;
	event_state[slot] = state;

	info = &ev->touch_event_buf[ev->head];
	info->state = state ? NT_EVENT_DOWN : NT_EVENT_UP;
	info->slot = slot;
	ktime_get_real_ts64(&info->touch_time);
	ev->head = (ev->head + 1) & (NOTHING_TOUCH_LAST_EVENTS_MAX - 1);
}
EXPORT_SYMBOL_GPL(last_touch_events_collect);

static void *nt_event_start(struct seq_file *m, loff_t *p)
{
	if (*p >= NOTHING_TOUCH_LAST_EVENTS_MAX)
		return NULL;

	return nt_events.touch_event_buf +
	       ((nt_events.head + *p) & (NOTHING_TOUCH_LAST_EVENTS_MAX - 1));
}

static void *nt_event_next(struct seq_file *m, void *v, loff_t *p)
{
	++*p;
	return nt_event_start(m, p);
}

static void nt_event_stop(struct seq_file *m, void *v)
{
}

static int nt_event_show(struct seq_file *m, void *v)
{
	struct nothing_touch_event *ev = v;
	struct rtc_time tm;

	if (ev->state == NT_EVENT_INIT)
		return 0;

	rtc_time64_to_tm(ev->touch_time.tv_sec, &tm);
	seq_printf(m, "%d-%02d-%02d %02d:%02d:%02d.%09ld UTC Finger (%2u) %s\n",
		   tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
		   tm.tm_min, tm.tm_sec, (long)ev->touch_time.tv_nsec, ev->slot,
		   ev->state == NT_EVENT_DOWN ? "P" : "R");
	return 0;
}

static const struct seq_operations nt_events_seq_ops = {
	.start	= nt_event_start,
	.next	= nt_event_next,
	.stop	= nt_event_stop,
	.show	= nt_event_show,
};

#define NT_TD()	(nt_pdata.touch_data[0])

#define NT_THP_ATTR(_node, _field)					\
static ssize_t _node##_show(struct device *dev,				\
			    struct device_attribute *attr, char *buf)	\
{									\
	return scnprintf(buf, PAGE_SIZE, "%d\n", NT_TD()->_field);	\
}									\
static ssize_t _node##_store(struct device *dev,			\
			     struct device_attribute *attr,		\
			     const char *buf, size_t count)		\
{									\
	int val;							\
									\
	if (kstrtoint(buf, 0, &val))					\
		return -EINVAL;						\
	pr_debug("%s: %d\n", __func__, val);				\
	NT_TD()->_field = val;						\
	nt_notify(#_node);						\
	return count;							\
}									\
static DEVICE_ATTR(_node, 0664, _node##_show, _node##_store)

NT_THP_ATTR(touch_thp_downthd, thp_downthreshold);
NT_THP_ATTR(touch_thp_upthd, thp_upthreshold);
NT_THP_ATTR(touch_thp_movethd, thp_movethreshold);
NT_THP_ATTR(touch_thp_islandthd, thp_islandthreshold);
NT_THP_ATTR(touch_thp_smooth, thp_smooth);
NT_THP_ATTR(touch_thp_noisefilter, thp_noisefilter);
NT_THP_ATTR(touch_thp_dump, thp_dump_raw);

#define NT_CHAR_RO_ATTR(_node, _cb)					\
static ssize_t _node##_show(struct device *dev,				\
			    struct device_attribute *attr, char *buf)	\
{									\
	if (!NT_TD()->_cb)						\
		return 0;						\
	return scnprintf(buf, PAGE_SIZE, "%c", NT_TD()->_cb());		\
}									\
static DEVICE_ATTR_RO(_node)

NT_CHAR_RO_ATTR(panel_vendor, panel_vendor_read);
NT_CHAR_RO_ATTR(panel_color, panel_color_read);
NT_CHAR_RO_ATTR(panel_display, panel_display_read);
NT_CHAR_RO_ATTR(touch_vendor, touch_vendor_read);

#define NT_INT_RO_ATTR(_node, _cb)					\
static ssize_t _node##_show(struct device *dev,				\
			    struct device_attribute *attr, char *buf)	\
{									\
	if (!NT_TD()->_cb)						\
		return 0;						\
	return scnprintf(buf, PAGE_SIZE, "%d\n", NT_TD()->_cb());	\
}									\
static DEVICE_ATTR_RO(_node)

NT_INT_RO_ATTR(touch_thp_tx_num, get_touch_tx_num);
NT_INT_RO_ATTR(touch_thp_rx_num, get_touch_rx_num);
NT_INT_RO_ATTR(touch_thp_x_resolution, get_touch_x_resolution);
NT_INT_RO_ATTR(touch_thp_y_resolution, get_touch_y_resolution);

#define NT_MODE_ATTR(_node, _mode)					\
static ssize_t _node##_show(struct device *dev,				\
			    struct device_attribute *attr, char *buf)	\
{									\
	if (!NT_TD()->getModeValue)					\
		return -ENODEV;						\
	return scnprintf(buf, PAGE_SIZE, "%d\n",			\
			 NT_TD()->getModeValue(_mode, GET_CUR_VALUE));	\
}									\
static ssize_t _node##_store(struct device *dev,			\
			     struct device_attribute *attr,		\
			     const char *buf, size_t count)		\
{									\
	unsigned int val;						\
									\
	if (!NT_TD()->setModeValue)					\
		return -ENODEV;						\
	if (kstrtouint(buf, 0, &val) || val > 1)			\
		return -EINVAL;						\
	NT_TD()->setModeValue(_mode, val);				\
	return count;							\
}									\
static DEVICE_ATTR_RW(_node)

NT_MODE_ATTR(gesture_single_tap_enabled, Touch_Singletap_Gesture);
NT_MODE_ATTR(gesture_double_tap_enabled, Touch_Doubletap_Mode);
NT_MODE_ATTR(fod_longpress_gesture_enabled, Touch_Fod_Longpress_Gesture);

static ssize_t palm_sensor_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	nt_pdata.palm_changed = false;
	return scnprintf(buf, PAGE_SIZE, "%d\n", nt_pdata.palm_value);
}

static ssize_t palm_sensor_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 0, &val))
		return -EINVAL;
	if (!NT_TD()->palm_sensor_write)
		return -ENODEV;

	NT_TD()->palm_sensor_write(!!val);
	return count;
}
static DEVICE_ATTR(palm_sensor, 0664, palm_sensor_show, palm_sensor_store);

static ssize_t prox_sensor_show(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	nt_pdata.prox_changed = false;
	return scnprintf(buf, PAGE_SIZE, "%d\n", nt_pdata.prox_value);
}

static ssize_t prox_sensor_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 0, &val))
		return -EINVAL;
	if (!NT_TD()->prox_sensor_write)
		return -ENODEV;

	NT_TD()->prox_sensor_write(!!val);
	return count;
}
static DEVICE_ATTR(prox_sensor, 0664, prox_sensor_show, prox_sensor_store);

static ssize_t enable_touch_raw_show(struct device *dev,
				     struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", NT_TD()->is_enable_touchraw);
}

static ssize_t enable_touch_raw_store(struct device *dev,
				      struct device_attribute *attr,
				      const char *buf, size_t count)
{
	int val, ret;

	if (kstrtoint(buf, 0, &val))
		return -EINVAL;

	if (val) {
		mutex_lock(&nt_dev.mutex);
		ret = nt_raw_alloc();
		mutex_unlock(&nt_dev.mutex);
		if (ret)
			return ret;
	}

	if (NT_TD()->enable_touch_raw)
		NT_TD()->enable_touch_raw(!!val);

	NT_TD()->is_enable_touchraw = !!val;
	nt_pdata.raw_tail = 0;
	nt_pdata.raw_head = 0;
	return count;
}
static DEVICE_ATTR(enable_touch_raw, 0664, enable_touch_raw_show,
		   enable_touch_raw_store);

static ssize_t enable_touch_delta_show(struct device *dev,
				       struct device_attribute *attr,
				       char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", NT_TD()->is_enable_touchdelta);
}

static ssize_t enable_touch_delta_store(struct device *dev,
					struct device_attribute *attr,
					const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 0, &val))
		return -EINVAL;

	if (NT_TD()->enable_touch_delta)
		NT_TD()->enable_touch_delta(!!val);

	NT_TD()->is_enable_touchdelta = !!val;
	return count;
}
static DEVICE_ATTR(enable_touch_delta, 0664, enable_touch_delta_show,
		   enable_touch_delta_store);

static ssize_t clicktouch_raw_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "1\n");
}

static ssize_t clicktouch_raw_store(struct device *dev,
				    struct device_attribute *attr,
				    const char *buf, size_t count)
{
	int val;

	if (kstrtoint(buf, 0, &val))
		return -EINVAL;

	if (NT_TD()->enable_clicktouch_raw)
		NT_TD()->enable_clicktouch_raw(val);
	return count;
}
static DEVICE_ATTR(clicktouch_raw, 0664, clicktouch_raw_show,
		   clicktouch_raw_store);

static ssize_t update_rawdata_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	struct nothing_touch_pdata *p = &nt_pdata;
	int remaining;

	if (!p->raw_data || p->raw_head == p->raw_tail)
		return scnprintf(buf, PAGE_SIZE, "0\n");

	if (p->raw_head < p->raw_tail)
		remaining = p->raw_tail - p->raw_head;
	else
		remaining = NOTHING_TOUCH_RAW_BUF_NUM - p->raw_head + p->raw_tail;

	memcpy(p->raw_data, p->raw_buf[p->raw_head], p->raw_len);

	spin_lock(&p->raw_lock);
	p->raw_head = (p->raw_head + 1) % NOTHING_TOUCH_RAW_BUF_NUM;
	spin_unlock(&p->raw_lock);

	return scnprintf(buf, PAGE_SIZE, "%d\n", remaining);
}

static ssize_t update_rawdata_store(struct device *dev,
				    struct device_attribute *attr,
				    const char *buf, size_t count)
{
	if (!nt_pdata.raw_data)
		return -ENOMEM;

	if (nt_pdata.raw_head != nt_pdata.raw_tail)
		nt_notify("update_rawdata");
	return count;
}
static DEVICE_ATTR(update_rawdata, 0664, update_rawdata_show,
		   update_rawdata_store);

static ssize_t touch_thp_cmd_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	struct nothing_touch_interface *td = NT_TD();
	int size;

	mutex_lock(&nt_dev.mutex);
	size = clamp(td->thp_cmd_size, 0, NT_BUF);
	memcpy(buf, td->thp_cmd_buf, size * sizeof(int));
	mutex_unlock(&nt_dev.mutex);
	return size * sizeof(int);
}

static ssize_t touch_thp_cmd_store(struct device *dev,
				   struct device_attribute *attr,
				   const char *buf, size_t count)
{
	struct nothing_touch_interface *td = NT_TD();
	unsigned int input[NT_BUF] = { 0 };
	bool in_num = false;
	int cnt = 0;
	const char *p;

	for (p = buf; *p; p++) {
		if (*p >= '0' && *p <= '9') {
			if (!in_num) {
				if (cnt >= NT_BUF)
					break;
				in_num = true;
				cnt++;
			}
			input[cnt - 1] = input[cnt - 1] * 10 + (*p - '0');
		} else if (*p == ' ') {
			in_num = false;
		} else {
			break;
		}
	}
	if (!cnt)
		return -EINVAL;

	mutex_lock(&nt_dev.mutex);
	memcpy(td->thp_cmd_buf, input, sizeof(int) * cnt);
	nt_notify_cmd(td, cnt);
	mutex_unlock(&nt_dev.mutex);
	return count;
}
static DEVICE_ATTR(touch_thp_cmd, 0664, touch_thp_cmd_show,
		   touch_thp_cmd_store);

static ssize_t suspend_state_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", nt_pdata.suspend_state);
}
static DEVICE_ATTR_RO(suspend_state);

static ssize_t fod_press_status_show(struct device *dev,
				     struct device_attribute *attr, char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n",
			 nt_pdata.fod_press_status_value);
}
static DEVICE_ATTR_RO(fod_press_status);

static ssize_t gesture_single_tap_state_show(struct device *dev,
					     struct device_attribute *attr,
					     char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "1\n");
}
static DEVICE_ATTR_RO(gesture_single_tap_state);

static ssize_t gesture_double_tap_state_show(struct device *dev,
					     struct device_attribute *attr,
					     char *buf)
{
	return scnprintf(buf, PAGE_SIZE, "1\n");
}
static DEVICE_ATTR_RO(gesture_double_tap_state);

static ssize_t resolution_factor_show(struct device *dev,
				      struct device_attribute *attr, char *buf)
{
	int factor = 1;

	if (NT_TD()->get_touch_super_resolution_factor)
		factor = NT_TD()->get_touch_super_resolution_factor();
	return scnprintf(buf, PAGE_SIZE, "%d", factor);
}
static DEVICE_ATTR_RO(resolution_factor);

static struct attribute *nt_attrs[] = {
	&dev_attr_enable_touch_raw.attr,
	&dev_attr_enable_touch_delta.attr,
	&dev_attr_touch_thp_cmd.attr,
	&dev_attr_clicktouch_raw.attr,
	&dev_attr_touch_thp_tx_num.attr,
	&dev_attr_touch_thp_rx_num.attr,
	&dev_attr_touch_thp_x_resolution.attr,
	&dev_attr_touch_thp_y_resolution.attr,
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
	&dev_attr_update_rawdata.attr,
	&dev_attr_suspend_state.attr,
	&dev_attr_fod_press_status.attr,
	&dev_attr_fod_longpress_gesture_enabled.attr,
	&dev_attr_gesture_single_tap_enabled.attr,
	&dev_attr_gesture_single_tap_state.attr,
	&dev_attr_gesture_double_tap_enabled.attr,
	&dev_attr_gesture_double_tap_state.attr,
	&dev_attr_resolution_factor.attr,
	NULL,
};

static int __init nothing_touch_init(void)
{
	int ret;

	nt_dev.class = nt_class_create(NT_CLASS_NAME);
	if (IS_ERR(nt_dev.class)) {
		ret = PTR_ERR(nt_dev.class);
		nt_dev.class = NULL;
		pr_err("%s: class create failed: %d\n", __func__, ret);
		return ret;
	}

	nt_dev.dev = device_create(nt_dev.class, NULL, 0, NULL, NT_DEVICE_NAME);
	if (IS_ERR(nt_dev.dev)) {
		ret = PTR_ERR(nt_dev.dev);
		nt_dev.dev = NULL;
		pr_err("%s: device create failed: %d\n", __func__, ret);
		goto err_class;
	}
	dev_set_drvdata(nt_dev.dev, &nt_pdata);

	nt_dev.attrs.attrs = nt_attrs;
	ret = sysfs_create_group(&nt_dev.dev->kobj, &nt_dev.attrs);
	if (ret) {
		pr_err("%s: sysfs group failed: %d\n", __func__, ret);
		goto err_device;
	}

	nt_pdata.last_touch_events_proc =
		proc_create_seq(NT_PROC_NAME, 0444, NULL, &nt_events_seq_ops);

	nt_dev.misc_dev.fops = &nt_fops;
	ret = misc_register(&nt_dev.misc_dev);
	if (ret) {
		pr_err("%s: misc register failed: %d\n", __func__, ret);
		goto err_proc;
	}

	nt_ready = true;
	pr_info("%s: ready\n", __func__);
	return 0;

err_proc:
	if (nt_pdata.last_touch_events_proc)
		remove_proc_entry(NT_PROC_NAME, NULL);
	nt_pdata.last_touch_events_proc = NULL;
	sysfs_remove_group(&nt_dev.dev->kobj, &nt_dev.attrs);
err_device:
	device_unregister(nt_dev.dev);
	nt_dev.dev = NULL;
err_class:
	class_destroy(nt_dev.class);
	nt_dev.class = NULL;
	return ret;
}

static void __exit nothing_touch_exit(void)
{
	nt_ready = false;

	misc_deregister(&nt_dev.misc_dev);
	if (nt_pdata.last_touch_events_proc) {
		remove_proc_entry(NT_PROC_NAME, NULL);
		nt_pdata.last_touch_events_proc = NULL;
	}
	sysfs_remove_group(&nt_dev.dev->kobj, &nt_dev.attrs);
	device_unregister(nt_dev.dev);
	nt_dev.dev = NULL;
	class_destroy(nt_dev.class);
	nt_dev.class = NULL;

	mutex_lock(&nt_dev.mutex);
	nt_raw_free();
	mutex_unlock(&nt_dev.mutex);
}

module_init(nothing_touch_init);
module_exit(nothing_touch_exit);

MODULE_DESCRIPTION("Nothing touch feature layer (Goodix / FocalTech)");
MODULE_LICENSE("GPL");
