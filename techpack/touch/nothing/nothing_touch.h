// SPDX-License-Identifier: GPL-2.0-only

#ifndef __NOTHING_TOUCH_H
#define __NOTHING_TOUCH_H

#include <linux/bits.h>
#include <linux/device.h>
#include <linux/types.h>

enum MODE_CMD {
	SET_CUR_VALUE = 0,
	GET_CUR_VALUE,
	GET_DEF_VALUE,
	GET_MIN_VALUE,
	GET_MAX_VALUE,
	GET_MODE_VALUE,
	RESET_MODE,
	SET_LONG_VALUE,
};

enum MODE_TYPE {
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
	Touch_Mode_NUM			= 20,
};

#define NOTHING_TOUCH_PALM	Touch_Mode_NUM
#define NOTHING_TOUCH_VALUES	(Touch_Mode_NUM + 1)

enum nothing_touch_rotation {
	NOTHING_TOUCH_ROTATION_0 = 0,
	NOTHING_TOUCH_ROTATION_90,
	NOTHING_TOUCH_ROTATION_180,
	NOTHING_TOUCH_ROTATION_270,
};

enum nothing_touch_panel_info {
	NOTHING_TOUCH_PANEL_VENDOR = 0,
	NOTHING_TOUCH_PANEL_DISPLAY,
	NOTHING_TOUCH_PANEL_COLOR,
};

struct nothing_touch_range {
	int def;
	int min;
	int max;
};

struct nothing_touch_ops {
	char vendor;
	unsigned long modes;
	unsigned long reset_lost;
	struct nothing_touch_range range[NOTHING_TOUCH_VALUES];
	int (*apply)(void *priv, unsigned long changed, const int *values);
	int (*get)(void *priv, int mode);
	u8 (*panel_info)(void *priv, int index);
};

int nothing_touch_register(const struct nothing_touch_ops *ops, void *priv);
void nothing_touch_unregister(void *priv);
void nothing_touch_suspend(void *priv);
void nothing_touch_resume(void *priv);
void nothing_touch_report_palm(bool on);
struct class *get_nothing_touch_class(void);

#endif /* __NOTHING_TOUCH_H */
