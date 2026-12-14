// SPDX-License-Identifier: GPL-2.0-only

#ifndef __NOTHING_TOUCH_H
#define __NOTHING_TOUCH_H

#include <linux/device.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/wait.h>
#include <linux/types.h>
#include <linux/ioctl.h>
#include <linux/miscdevice.h>
#include <linux/proc_fs.h>
#include <linux/uaccess.h>
#include <linux/debugfs.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/poll.h>
#include <linux/slab.h>
#include <linux/mempolicy.h>
#include <linux/dma-mapping.h>
#include <linux/export.h>
#include <linux/rtc.h>
#include <linux/seq_file.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/time.h>
#include <linux/time64.h>

#define NOTHING_TOUCH_VALUE_TYPE_SIZE	6
#define NOTHING_TOUCH_MAX_BUF_SIZE	256
#define NOTHING_TOUCH_MAX_TOUCH_ID	10
#define NOTHING_TOUCH_RAW_BUF_NUM	4
#define NOTHING_TOUCH_THP_CMD_BASE	1000
#define NOTHING_TOUCH_LAST_EVENTS_MAX	512
#define BTN_INFO			0x152

enum nothing_touch_suspend_state {
	NOTHING_TOUCH_RESUME = 0,
	NOTHING_TOUCH_SUSPEND,
	NOTHING_TOUCH_LP1,
	NOTHING_TOUCH_LP2,
};

enum nothing_touch_mode_cmd {
	SET_CUR_VALUE = 0,
	GET_CUR_VALUE,
	GET_DEF_VALUE,
	GET_MIN_VALUE,
	GET_MAX_VALUE,
	GET_MODE_VALUE,
	RESET_MODE,
	SET_LONG_VALUE,
};

enum nothing_touch_mode_type {
	Touch_Game_Mode			= 0,
	Touch_Active_MODE		= 1,
	Touch_UP_THRESHOLD		= 2,
	Touch_Tolerance			= 3,
	Touch_Aim_Sensitivity		= 4,
	Touch_Tap_Stability		= 5,
	Touch_Expert_Mode		= 6,
	Touch_Edge_Filter		= 7,
	Touch_Panel_Orientation		= 8,
	Touch_Report_Rate		= 9,
	Touch_Fod_Enable		= 10,
	Touch_Aod_Enable		= 11,
	Touch_Resist_RF			= 12,
	Touch_Idle_Time			= 13,
	Touch_Doubletap_Mode		= 14,
	Touch_Grip_Mode			= 15,
	Touch_FodIcon_Enable		= 16,
	Touch_Nonui_Mode		= 17,
	Touch_Debug_Level		= 18,
	Touch_Power_Status		= 19,
	Touch_Fod_Longpress_Gesture	= 20,
	Touch_Singletap_Gesture		= 21,
	Touch_Mode_NUM			= 22,

	THP_LOCK_SCAN_MODE		= NOTHING_TOUCH_THP_CMD_BASE + 0,
	THP_FOD_DOWNUP_CTL		= NOTHING_TOUCH_THP_CMD_BASE + 1,
	THP_SELF_CAP_SCAN		= NOTHING_TOUCH_THP_CMD_BASE + 2,
	THP_REPORT_POINT_SWITCH		= NOTHING_TOUCH_THP_CMD_BASE + 3,
	THP_HAL_INIT_READY		= NOTHING_TOUCH_THP_CMD_BASE + 4,
	THP_HAL_VSYNC_MODE		= NOTHING_TOUCH_THP_CMD_BASE + 9,
	THP_HAL_CHARGING_STATUS		= NOTHING_TOUCH_THP_CMD_BASE + 10,
	THP_HAL_REPORT_RATE		= NOTHING_TOUCH_THP_CMD_BASE + 11,
	THP_HAL_DISPLAY_FPS		= NOTHING_TOUCH_THP_CMD_BASE + 12,
	THP_KNOCK_FRAME_COUNT		= NOTHING_TOUCH_THP_CMD_BASE + 13,
	THP_HAL_FILM_SENSOR		= NOTHING_TOUCH_THP_CMD_BASE + 15,
};

struct nothing_touch_interface {
	int thp_cmd_buf[NOTHING_TOUCH_MAX_BUF_SIZE];
	int thp_cmd_size;
	int touch_mode[Touch_Mode_NUM][NOTHING_TOUCH_VALUE_TYPE_SIZE];

	int (*setModeValue)(int Mode, int value);
	int (*setModeLongValue)(int Mode, int value_len, int *value);
	int (*getModeValue)(int Mode, int value_type);
	int (*getModeAll)(int Mode, int *modevalue);
	int (*resetMode)(int Mode);

	int (*prox_sensor_read)(void);
	int (*prox_sensor_write)(int on);
	int (*palm_sensor_read)(void);
	int (*palm_sensor_write)(int on);

	int (*get_touch_rx_num)(void);
	int (*get_touch_tx_num)(void);
	int (*get_touch_x_resolution)(void);
	int (*get_touch_y_resolution)(void);
	int (*get_touch_super_resolution_factor)(void);

	int (*enable_touch_raw)(bool en);
	int (*enable_clicktouch_raw)(int count);
	int (*enable_touch_delta)(bool en);

	u8 (*panel_vendor_read)(void);
	u8 (*panel_color_read)(void);
	u8 (*panel_display_read)(void);
	char (*touch_vendor_read)(void);

	int long_mode_len;
	int long_mode_value[NOTHING_TOUCH_MAX_BUF_SIZE];

	bool is_enable_touchraw;
	bool is_enable_touchdelta;
	int thp_downthreshold;
	int thp_upthreshold;
	int thp_movethreshold;
	int thp_noisefilter;
	int thp_islandthreshold;
	int thp_smooth;
	int thp_dump_raw;
};

struct nothing_touch {
	struct miscdevice misc_dev;
	struct device *dev;
	struct class *class;
	struct attribute_group attrs;
	struct mutex mutex;
	struct mutex palm_mutex;
	struct mutex prox_mutex;
	struct mutex gesture_single_tap_mutex;
	struct mutex gesture_double_tap_mutex;
	struct mutex fod_press_status_mutex;
	wait_queue_head_t wait_queue;
};

enum nothing_touch_event_state {
	NT_EVENT_INIT,
	NT_EVENT_DOWN,
	NT_EVENT_UP,
};

struct nothing_touch_event {
	u32 slot;
	enum nothing_touch_event_state state;
	struct timespec64 touch_time;
};

struct nothing_last_touch_event {
	int head;
	struct nothing_touch_event touch_event_buf[NOTHING_TOUCH_LAST_EVENTS_MAX];
};

struct nothing_touch_pdata {
	struct nothing_touch *device;
	struct nothing_touch_interface *touch_data[2];
	int suspend_state;
	dma_addr_t phy_base;
	int raw_head;
	int raw_tail;
	int raw_len;
	unsigned int *raw_buf[NOTHING_TOUCH_RAW_BUF_NUM];
	unsigned int *raw_data;
	spinlock_t raw_lock;
	int palm_value;
	bool palm_changed;
	int prox_value;
	bool prox_changed;
	const char *name;
	int fod_press_status_value;
	struct proc_dir_entry *last_touch_events_proc;
	struct nothing_last_touch_event *last_touch_events;
};

struct nothing_touch *nothing_touch_dev_get(int minor);
struct class *get_nothing_touch_class(void);
struct device *get_nothing_touch_dev(void);
bool nothing_touch_ready(void);

int nothingtouch_register_modedata(int touch_id,
				   struct nothing_touch_interface *data);

int nothing_touch_set_suspend_state(int state);

int update_palm_sensor_value(int value);
int update_prox_sensor_value(int value);
int update_fod_press_status(int value);
int notify_gesture_single_tap(void);
int notify_gesture_double_tap(void);

int copy_touch_rawdata(char *raw_base, int len);
int update_touch_rawdata(void);
int update_clicktouch_raw(void);

void last_touch_events_collect(int slot, int state);

#endif
