/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * FocalTech touch <-> Nothing touch feature framework glue.
 * Ported from the Xiaomi FTS_XIAOMI_TOUCHFEATURE block (game mode, expert
 * mode, orientation, edge filter, palm sensor, double-tap/AOD state).
 */
#ifndef __FOCALTECH_NT_H__
#define __FOCALTECH_NT_H__

#include <linux/types.h>

struct fts_ts_data;

#ifdef CONFIG_TOUCHSCREEN_FTS_NT_TOUCHFEATURE
int fts_nt_init(struct fts_ts_data *ts_data);
void fts_nt_exit(struct fts_ts_data *ts_data);
/* re-apply game mode / edge / orientation / palm after reset or resume */
void fts_nt_recovery(struct fts_ts_data *ts_data);
/* call from the touch irq path, reports palm state when enabled */
void fts_nt_palm_poll(struct fts_ts_data *ts_data);
/* call from suspend: clears a stale palm state */
void fts_nt_suspend(struct fts_ts_data *ts_data);
/* optional: lockdown bytes behind panel_vendor/color/display nodes */
void fts_nt_set_lockdown(const u8 *info, int len);
/* bit0 = double tap, bit1 = AOD  */
u8 fts_nt_gesture_status(void);
#else
static inline int fts_nt_init(struct fts_ts_data *ts_data) { return 0; }
static inline void fts_nt_exit(struct fts_ts_data *ts_data) { }
static inline void fts_nt_recovery(struct fts_ts_data *ts_data) { }
static inline void fts_nt_palm_poll(struct fts_ts_data *ts_data) { }
static inline void fts_nt_suspend(struct fts_ts_data *ts_data) { }
static inline void fts_nt_set_lockdown(const u8 *info, int len) { }
static inline u8 fts_nt_gesture_status(void) { return 0; }
#endif

#endif /* __FOCALTECH_NT_H__ */
