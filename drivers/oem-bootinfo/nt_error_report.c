// SPDX-License-Identifier: GPL-2.0
/*
 * Minimal nt_error_report implementation: logs the error from a
 * workqueue so callers in atomic/hot paths are never blocked.
 */
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/workqueue.h>
#include <linux/atomic.h>
#include <linux/nt_error_report.h>

static const char * const nt_er_names[] = {
	[NT_DISP_ERR]  = "display",
	[NT_BATT_ERR]  = "battery",
	[NT_UFS_ERR]   = "ufs",
	[NT_GLINK_ERR] = "glink",
	[NT_DSI_ERR]   = "dsi",
	[NT_OIS1_ERR]  = "ois1",
	[NT_OIS2_ERR]  = "ois2",
};

struct nt_er_entry {
	struct work_struct work;
	atomic_t count;
};

static struct nt_er_entry nt_er_entries[ARRAY_SIZE(nt_er_names)];
static bool nt_er_ready;

static void nt_er_work_fn(struct work_struct *work)
{
	struct nt_er_entry *e = container_of(work, struct nt_er_entry, work);
	int type = e - nt_er_entries;
	int n = atomic_xchg(&e->count, 0);

	if (n)
		NT_ER_ERR_PRINT("%s error reported (%d time(s))\n",
				nt_er_names[type], n);
}

void nt_er_in_schedule(int err_type)
{
	if (err_type < 0 || err_type >= ARRAY_SIZE(nt_er_entries))
		return;

	if (!READ_ONCE(nt_er_ready)) {
		NT_ER_ERR_PRINT("%s error (early, not scheduled)\n",
				nt_er_names[err_type]);
		return;
	}

	atomic_inc(&nt_er_entries[err_type].count);
	schedule_work(&nt_er_entries[err_type].work);
}
EXPORT_SYMBOL(nt_er_in_schedule);

static int __init nt_er_init(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(nt_er_entries); i++) {
		INIT_WORK(&nt_er_entries[i].work, nt_er_work_fn);
		atomic_set(&nt_er_entries[i].count, 0);
	}
	smp_wmb();
	WRITE_ONCE(nt_er_ready, true);
	return 0;
}
early_initcall(nt_er_init);
