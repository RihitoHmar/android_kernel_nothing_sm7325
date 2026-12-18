// SPDX-License-Identifier: GPL-2.0-only
/*
 * FocalTech touch <-> Nothing touch feature framework glue.
 * Logic ported from the Xiaomi focaltech_core.c touchfeature block, with the
 * state kept here so focaltech_core.c only needs five small hooks.
 */
#include <linux/device.h>
#include <linux/of.h>
#include "focaltech_core.h"
#include "focaltech_nt.h"
#include "nothing_touch.h"

/*
 * Register addresses come from the Xiaomi focaltech_common.h. Until they are
 * added here, game mode state/sysfs still work but orientation, edge filter
 * and palm register access are compiled out.
 */
#if defined(FTS_REG_ORIENTATION) && defined(FTS_REG_EDGE_FILTER_LEVEL) && \
	defined(FTS_PALM_DATA) && defined(FTS_PALM_EN) && \
	defined(FTS_PALM_ON) && defined(FTS_PALM_OFF)
#define FTS_NT_HAS_REGS 1
#else
#define FTS_NT_HAS_REGS 0
#endif

#define FTS_NT_TOUCH_ID		0
#define FTS_NT_GAME_CMD		0xC1
#define FTS_NT_GESTURE_DOUBLETAP	0
#define FTS_NT_GESTURE_AOD		1

#define ORIENTATION_0_OR_180	0
#define NORMAL_ORIENTATION_90	1
#define NORMAL_ORIENTATION_270	2
#define GAME_ORIENTATION_90	3
#define GAME_ORIENTATION_270	4

#define NT_PANEL_ORIENTATION_0		0
#define NT_PANEL_ORIENTATION_90		1
#define NT_PANEL_ORIENTATION_180	2
#define NT_PANEL_ORIENTATION_270	3

#define TM(m, t)	(nt.iface.touch_mode[m][t])

struct fts_nt {
	struct fts_ts_data *ts;
	struct nothing_touch_interface iface;
	struct mutex lock;	/* mode table + register updates */
	bool registered;
	bool dt_ok;		/* tuning arrays present in DT */
	bool legacy;		/* direct-register profile (FT3519T/FT3658U family) */
	bool gamemode;
	bool expert;
	int palm_switch;
	u8 gesture_status;
	u8 lockdown[8];
	u32 def[4];
	u32 range[5];
	u32 expert_arr[12];
};

static struct fts_nt nt;

static void fts_nt_parse_dt(struct fts_ts_data *ts)
{
	struct device_node *np = ts->dev ? ts->dev->of_node : NULL;
	int i;

	for (i = 0; i < 4; i++)
		nt.def[i] = 3;

	nt.dt_ok = np &&
		!of_property_read_u32_array(np, "focaltech,touch-def-array",
					    nt.def, 4) &&
		!of_property_read_u32_array(np, "focaltech,touch-range-array",
					    nt.range, 5) &&
		!of_property_read_u32_array(np, "focaltech,touch-expert-array",
					    nt.expert_arr, 12);

	/* values are used as 1-based table indexes */
	for (i = 0; i < 4; i++)
		nt.def[i] = clamp_t(u32, nt.def[i], 1, 5);

	/*
	 * "focaltech,nt-legacy-regs": use the direct register map of the
	 * FT3519T/FT3658U Xiaomi drivers (0x86/0x81/0x85/0x8D, palm 0x9A/0x9B)
	 * instead of the 0xC1 game command + DT tuning arrays.
	 */
	nt.legacy = np && of_property_read_bool(np, "focaltech,nt-legacy-regs");

	if (nt.legacy)
		FTS_INFO("using legacy register profile");
	else if (!nt.dt_ok)
		FTS_INFO("touch tuning arrays missing in DT, game tuning cmd disabled");
}

static void fts_nt_init_table(void)
{
	int i;
	static const int rng[][3] = {	/* mode, min, max */
		{ NT_Game_Mode, 0, 1 },
		{ NT_Active_Mode, 0, 1 },
		{ NT_UP_THRESHOLD, 1, 5 },
		{ NT_Tolerance, 1, 5 },
		{ NT_Aim_Sensitivity, 1, 5 },
		{ NT_Tap_Stability, 1, 5 },
		{ NT_Expert_Mode, 1, 3 },
		{ NT_Edge_Filter, 0, 3 },
		{ NT_Panel_Orientation, 0, 3 },
	};
	const int def[NT_Mode_NUM] = {
		[NT_Game_Mode] = 0,
		[NT_Active_Mode] = 0,
		[NT_UP_THRESHOLD] = nt.def[0],
		[NT_Tolerance] = nt.def[1],
		[NT_Aim_Sensitivity] = nt.def[2],
		[NT_Tap_Stability] = nt.def[3],
		[NT_Expert_Mode] = 1,
		[NT_Edge_Filter] = 2,
		[NT_Panel_Orientation] = 0,
	};

	for (i = 0; i < ARRAY_SIZE(rng); i++) {
		int m = rng[i][0];

		TM(m, NT_GET_MIN_VALUE) = rng[i][1];
		TM(m, NT_GET_MAX_VALUE) = rng[i][2];
		TM(m, NT_GET_DEF_VALUE) = def[m];
		TM(m, NT_SET_CUR_VALUE) = def[m];
		TM(m, NT_GET_CUR_VALUE) = def[m];
	}

	if (nt.legacy) {
		/* levels 0..4, 2 is the IC default; edge filter 0..3 */
		static const int lv[][4] = {	/* mode, min, max, def */
			{ NT_UP_THRESHOLD, 0, 4, 2 },
			{ NT_Tolerance, 0, 4, 2 },
			{ NT_Edge_Filter, 0, 3, 0 },
		};

		for (i = 0; i < ARRAY_SIZE(lv); i++) {
			int m = lv[i][0];

			TM(m, NT_GET_MIN_VALUE) = lv[i][1];
			TM(m, NT_GET_MAX_VALUE) = lv[i][2];
			TM(m, NT_GET_DEF_VALUE) = lv[i][3];
			TM(m, NT_SET_CUR_VALUE) = lv[i][3];
			TM(m, NT_GET_CUR_VALUE) = lv[i][3];
		}
	}
}

static bool fts_nt_mode_valid(int mode)
{
	return mode >= 0 && mode <= NT_Panel_Orientation;
}

static void fts_nt_restore(int mode, int type)
{
	TM(mode, NT_SET_CUR_VALUE) = TM(mode, type);
}

static void fts_nt_restore_normal(void)
{
	int i;

	for (i = 0; i < NT_Panel_Orientation; i++)
		fts_nt_restore(i, NT_GET_DEF_VALUE);
}

static void fts_nt_game_cmd(u8 *cmd)
{
	int v;

	cmd[1] = (u8)TM(NT_Game_Mode, NT_SET_CUR_VALUE);
	cmd[2] = TM(NT_Active_Mode, NT_SET_CUR_VALUE) ? 30 : 3;

	if (nt.expert) {
		v = clamp(TM(NT_Expert_Mode, NT_SET_CUR_VALUE), 1, 3);
		cmd[3] = (u8)nt.expert_arr[(v - 1) * 4];
		cmd[4] = (u8)nt.expert_arr[(v - 1) * 4 + 1];
		cmd[5] = (u8)nt.expert_arr[(v - 1) * 4 + 2];
		cmd[6] = (u8)nt.expert_arr[(v - 1) * 4 + 3];
	} else {
		v = clamp(TM(NT_Tolerance, NT_SET_CUR_VALUE), 1, 5);
		cmd[3] = (u8)nt.range[v - 1];
		v = clamp(TM(NT_UP_THRESHOLD, NT_SET_CUR_VALUE), 1, 5);
		cmd[4] = (u8)nt.range[v - 1];
		v = clamp(TM(NT_Aim_Sensitivity, NT_SET_CUR_VALUE), 1, 5);
		cmd[5] = (u8)nt.range[v - 1];
		v = clamp(TM(NT_Tap_Stability, NT_SET_CUR_VALUE), 1, 5);
		cmd[6] = (u8)nt.range[v - 1];
	}
}

static void fts_nt_write_reg_mode(int mode, u8 addr, u8 val)
{
	if (fts_write_reg(addr, val) < 0) {
		FTS_ERROR("write touch mode:%d reg failed", mode);
		return;
	}
	FTS_INFO("write touch mode:%d, value:%d, addr:0x%02X", mode, val, addr);
	TM(mode, NT_GET_CUR_VALUE) = TM(mode, NT_SET_CUR_VALUE);
}

#define NT_LREG_GAME	0x86	/* 0 = game mode on, 1 = off */
#define NT_LREG_SENS	0x81
#define NT_LREG_TOL	0x85
#define NT_LREG_EDGE	0x8D	/* value = level + 1, 0 = off */

static const u8 nt_lvl_sens[5] = { 0x04, 0x03, 0x00, 0x01, 0x02 };
static const u8 nt_lvl_tol[5] = { 0x05, 0x04, 0x00, 0x01, 0x02 };

static bool fts_nt_wr(u8 reg, u8 val)
{
	if (fts_write_reg(reg, val) < 0) {
		FTS_ERROR("write reg 0x%02X=0x%02X failed", reg, val);
		return false;
	}
	return true;
}

/*
 * Legacy profile, caller holds nt.lock. Tuning values are only pushed while
 * game mode is on; leaving game mode restores the IC defaults, entering it
 * re-writes everything, so the state also survives resets (see recovery).
 */
static void fts_nt_apply_legacy(void)
{
	bool game = !!TM(NT_Game_Mode, NT_SET_CUR_VALUE);
	bool was = !!TM(NT_Game_Mode, NT_GET_CUR_VALUE);
	int sens = clamp(TM(NT_UP_THRESHOLD, NT_SET_CUR_VALUE), 0, 4);
	int tol = clamp(TM(NT_Tolerance, NT_SET_CUR_VALUE), 0, 4);
	int edge = clamp(TM(NT_Edge_Filter, NT_SET_CUR_VALUE), 0, 3);
	bool ok = true;

	if (!game) {
		if (was) {
			ok = fts_nt_wr(NT_LREG_GAME, 1) &&
			     fts_nt_wr(NT_LREG_SENS, 0x00) &&
			     fts_nt_wr(NT_LREG_TOL, 0x03) &&
			     fts_nt_wr(NT_LREG_EDGE, 0x00);
			if (ok)
				TM(NT_Game_Mode, NT_GET_CUR_VALUE) = 0;
		}
	} else {
		if (!was)
			ok = fts_nt_wr(NT_LREG_GAME, 0);
		if (ok && (!was || sens != TM(NT_UP_THRESHOLD, NT_GET_CUR_VALUE)))
			ok = fts_nt_wr(NT_LREG_SENS, nt_lvl_sens[sens]);
		if (ok && (!was || tol != TM(NT_Tolerance, NT_GET_CUR_VALUE)))
			ok = fts_nt_wr(NT_LREG_TOL, nt_lvl_tol[tol]);
		if (ok && (!was || edge != TM(NT_Edge_Filter, NT_GET_CUR_VALUE)))
			ok = fts_nt_wr(NT_LREG_EDGE, edge + 1);
		if (ok) {
			TM(NT_Game_Mode, NT_GET_CUR_VALUE) = 1;
			TM(NT_UP_THRESHOLD, NT_GET_CUR_VALUE) = sens;
			TM(NT_Tolerance, NT_GET_CUR_VALUE) = tol;
			TM(NT_Edge_Filter, NT_GET_CUR_VALUE) = edge;
		}
	}

	if (ok) {
		nt.gamemode = game;
		/* modes without a legacy register are state-only */
		TM(NT_Active_Mode, NT_GET_CUR_VALUE) =
			TM(NT_Active_Mode, NT_SET_CUR_VALUE);
		TM(NT_Panel_Orientation, NT_GET_CUR_VALUE) =
			TM(NT_Panel_Orientation, NT_SET_CUR_VALUE);
		TM(NT_Expert_Mode, NT_GET_CUR_VALUE) =
			TM(NT_Expert_Mode, NT_SET_CUR_VALUE);
	}
}

/* caller holds nt.lock */
static void fts_nt_apply(struct fts_ts_data *ts)
{
	int mode;
	u8 __maybe_unused val;
	bool game_changed = false;
	u8 cmd[7] = { FTS_NT_GAME_CMD, 0, 0, 0, 0, 0, 0 };

#if defined(CONFIG_PM) && FTS_PATCH_COMERR_PM
	if (ts->pm_suspend) {
		FTS_ERROR("system suspended, don't set touch mode data");
		return;
	}
#endif
	pm_stay_awake(ts->dev);

	if (nt.legacy) {
		fts_nt_apply_legacy();
		pm_relax(ts->dev);
		return;
	}

	if (nt.dt_ok) {
		fts_nt_game_cmd(cmd);
		if (fts_write(cmd, sizeof(cmd)) < 0) {
			FTS_ERROR("write game mode parameter failed");
		} else {
			for (mode = NT_Game_Mode; mode <= NT_Expert_Mode;
			     mode++) {
				if (mode == NT_Game_Mode &&
				    TM(mode, NT_GET_CUR_VALUE) !=
					    TM(mode, NT_SET_CUR_VALUE)) {
					game_changed = true;
					nt.gamemode = TM(mode, NT_SET_CUR_VALUE);
				}
				TM(mode, NT_GET_CUR_VALUE) =
					TM(mode, NT_SET_CUR_VALUE);
			}
		}
	} else {
		/* no tuning tables: only track the game mode flag */
		if (TM(NT_Game_Mode, NT_GET_CUR_VALUE) !=
		    TM(NT_Game_Mode, NT_SET_CUR_VALUE)) {
			game_changed = true;
			nt.gamemode = TM(NT_Game_Mode, NT_SET_CUR_VALUE);
			TM(NT_Game_Mode, NT_GET_CUR_VALUE) =
				TM(NT_Game_Mode, NT_SET_CUR_VALUE);
		}
	}

#if FTS_NT_HAS_REGS
	val = TM(NT_Panel_Orientation, NT_SET_CUR_VALUE);
	if (val != TM(NT_Panel_Orientation, NT_GET_CUR_VALUE) || game_changed) {
		if (val == NT_PANEL_ORIENTATION_90)
			val = nt.gamemode ? GAME_ORIENTATION_90 :
					    NORMAL_ORIENTATION_90;
		else if (val == NT_PANEL_ORIENTATION_270)
			val = nt.gamemode ? GAME_ORIENTATION_270 :
					    NORMAL_ORIENTATION_270;
		else
			val = ORIENTATION_0_OR_180;
		fts_nt_write_reg_mode(NT_Panel_Orientation,
				      FTS_REG_ORIENTATION, val);
	}

	val = TM(NT_Edge_Filter, NT_SET_CUR_VALUE);
	if (val != TM(NT_Edge_Filter, NT_GET_CUR_VALUE))
		fts_nt_write_reg_mode(NT_Edge_Filter,
				      FTS_REG_EDGE_FILTER_LEVEL, val);
#else
	/* keep cur == set so game mode state does not re-trigger */
	TM(NT_Panel_Orientation, NT_GET_CUR_VALUE) =
		TM(NT_Panel_Orientation, NT_SET_CUR_VALUE);
	TM(NT_Edge_Filter, NT_GET_CUR_VALUE) =
		TM(NT_Edge_Filter, NT_SET_CUR_VALUE);
#endif

	pm_relax(ts->dev);
}

static void fts_nt_gesture_update(int bit, bool enable)
{
	if (enable)
		nt.gesture_status |= BIT(bit);
	else
		nt.gesture_status &= ~BIT(bit);

	if (nt.ts)
		nt.ts->gesture_support = nt.gesture_status != 0;
	FTS_INFO("gesture state:0x%02X (AOD:%d DoubleTap:%d)", nt.gesture_status,
		 !!(nt.gesture_status & BIT(FTS_NT_GESTURE_AOD)),
		 !!(nt.gesture_status & BIT(FTS_NT_GESTURE_DOUBLETAP)));
}

static int fts_nt_set_mode_value(int mode, int value)
{
	int ret = 0;

	if (!nt.ts || mode < 0 || mode >= NT_Mode_NUM)
		return -EINVAL;

	mutex_lock(&nt.lock);
	if (mode == NT_Doubletap_Mode && value >= 0) {
		fts_nt_gesture_update(FTS_NT_GESTURE_DOUBLETAP, value != 0);
		goto out;
	}
	if (mode == NT_Aod_Enable && value >= 0) {
		fts_nt_gesture_update(FTS_NT_GESTURE_AOD, value != 0);
		goto out;
	}
	if (!fts_nt_mode_valid(mode)) {
		ret = -EINVAL;
		goto out;
	}

	if (mode == NT_Expert_Mode)
		nt.expert = true;
	else if (mode >= NT_UP_THRESHOLD && mode <= NT_Tap_Stability)
		nt.expert = false;

	TM(mode, NT_SET_CUR_VALUE) = clamp(value, TM(mode, NT_GET_MIN_VALUE),
					   TM(mode, NT_GET_MAX_VALUE));
	fts_nt_apply(nt.ts);
out:
	mutex_unlock(&nt.lock);
	return ret;
}

static int fts_nt_reset_mode(int mode)
{
	if (!nt.ts)
		return -ENODEV;
	if (mode < 0 || mode >= NT_Report_Rate)
		return -EINVAL;

	mutex_lock(&nt.lock);
	if (mode == NT_Game_Mode) {
		fts_nt_restore_normal();
		nt.expert = false;
	} else {
		fts_nt_restore(mode, NT_GET_DEF_VALUE);
	}
	fts_nt_apply(nt.ts);
	mutex_unlock(&nt.lock);
	return 0;
}

static int fts_nt_get_mode_value(int mode, int type)
{
	if (mode < 0 || mode >= NT_Mode_NUM || type < 0 ||
	    type >= NT_VALUE_TYPE_SIZE)
		return -EINVAL;
	return TM(mode, type);
}

static int fts_nt_get_mode_all(int mode, int *value)
{
	if (mode < 0 || mode >= NT_Mode_NUM)
		return -EINVAL;
	value[0] = TM(mode, NT_GET_CUR_VALUE);
	value[1] = TM(mode, NT_GET_DEF_VALUE);
	value[2] = TM(mode, NT_GET_MIN_VALUE);
	value[3] = TM(mode, NT_GET_MAX_VALUE);
	return 0;
}

/* palm sensor */
struct fts_nt_palm_regs {
	u8 en, data, on, off;
};

static bool fts_nt_palm_regs_get(struct fts_nt_palm_regs *r)
{
	if (nt.legacy) {
		r->en = 0x9A;
		r->data = 0x9B;
		r->on = 0x01;
		r->off = 0x00;
		return true;
	}
#if FTS_NT_HAS_REGS
	r->en = FTS_PALM_EN;
	r->data = FTS_PALM_DATA;
	r->on = FTS_PALM_ON;
	r->off = FTS_PALM_OFF;
	return true;
#else
	return false;
#endif
}

static int fts_nt_palm_cmd(int on)
{
	struct fts_nt_palm_regs r;
	int ret;

	if (!fts_nt_palm_regs_get(&r))
		return -EOPNOTSUPP;

	ret = fts_write_reg(r.en, on ? r.on : r.off);
	if (ret < 0)
		FTS_ERROR("set palm sensor switch failed");
	else
		FTS_INFO("set palm sensor switch: %d", on);
	return ret;
}

static int fts_nt_palm_write(int on)
{
	if (!nt.ts)
		return -EINVAL;
	/* value 3 is a userspace keep-alive: just publish it (Xiaomi quirk) */
	if (on == 3) {
		update_palm_sensor_value(3);
		return 0;
	}
	on = !!on;
	nt.palm_switch = on;
	if (nt.ts->suspended)
		return 0;
	return fts_nt_palm_cmd(on);
}

void fts_nt_palm_poll(struct fts_ts_data *ts)
{
	struct fts_nt_palm_regs r;
	u8 v;

	if (!nt.registered || !nt.palm_switch || !fts_nt_palm_regs_get(&r))
		return;
	if (fts_read_reg(r.data, &v) < 0)
		return;
	if (v == 0x00 || v == 0x01)
		update_palm_sensor_value(v);
}

void fts_nt_suspend(struct fts_ts_data *ts)
{
	if (!nt.registered)
		return;
	/* don't leave a stale "palm on" behind while the panel is off */
	if (nt.palm_switch)
		update_palm_sensor_value(0);
}

/* panel info */
void fts_nt_set_lockdown(const u8 *info, int len)
{
	memcpy(nt.lockdown, info, min_t(int, len, (int)sizeof(nt.lockdown)));
}

static u8 fts_nt_panel_vendor(void)  { return nt.lockdown[0]; }
static u8 fts_nt_panel_display(void) { return nt.lockdown[1]; }
static u8 fts_nt_panel_color(void)   { return nt.lockdown[2]; }
static char fts_nt_touch_vendor(void) { return '3'; }

u8 fts_nt_gesture_status(void)
{
	return nt.gesture_status;
}

void fts_nt_recovery(struct fts_ts_data *ts)
{
	if (!nt.registered)
		return;

	mutex_lock(&nt.lock);
	TM(NT_Game_Mode, NT_GET_CUR_VALUE) = TM(NT_Game_Mode, NT_GET_DEF_VALUE);
	TM(NT_Panel_Orientation, NT_GET_CUR_VALUE) =
		TM(NT_Panel_Orientation, NT_GET_DEF_VALUE);
	TM(NT_Edge_Filter, NT_GET_CUR_VALUE) =
		TM(NT_Edge_Filter, NT_GET_DEF_VALUE);
	fts_nt_apply(ts);
	mutex_unlock(&nt.lock);

	if (nt.palm_switch)
		fts_nt_palm_cmd(nt.palm_switch);
}

int fts_nt_init(struct fts_ts_data *ts)
{
	int ret;

	if (nt.registered)
		return 0;

	mutex_init(&nt.lock);
	nt.ts = ts;
	fts_nt_parse_dt(ts);
	fts_nt_init_table();

	nt.iface.set_mode_value = fts_nt_set_mode_value;
	nt.iface.get_mode_value = fts_nt_get_mode_value;
	nt.iface.get_mode_all = fts_nt_get_mode_all;
	nt.iface.reset_mode = fts_nt_reset_mode;
	nt.iface.palm_sensor_write = fts_nt_palm_write;
	nt.iface.panel_vendor_read = fts_nt_panel_vendor;
	nt.iface.panel_color_read = fts_nt_panel_color;
	nt.iface.panel_display_read = fts_nt_panel_display;
	nt.iface.touch_vendor_read = fts_nt_touch_vendor;

	ret = nothing_touch_register_interface(FTS_NT_TOUCH_ID, &nt.iface);
	if (ret) {
		FTS_ERROR("nothing_touch register failed:%d (loaded?)", ret);
		nt.ts = NULL;
		return ret;
	}
	nt.registered = true;
	FTS_INFO("nothing_touch interface registered");
	return 0;
}

void fts_nt_exit(struct fts_ts_data *ts)
{
	if (!nt.registered)
		return;
	nothing_touch_unregister_interface(FTS_NT_TOUCH_ID);
	nt.registered = false;
	nt.ts = NULL;
}
